"""Unit tests for relay.py routing and authentication. Run: python test_relay.py"""
import asyncio
import random
import secrets
import socket
import unittest

import relay
from relay import DOWN, HELLO, REGISTRY, UP, Relay, room_id, slot_digest

INNER = 32


class Clock:
    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now


class RelayTests(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        self.relay = Relay(clock=self.clock)
        self.host = secrets.token_bytes(16)
        self.guests = {i: secrets.token_bytes(16) for i in (1, 2)}
        self.room = room_id(self.host)
        self.addr = {0: ("203.0.113.1", 5000), 1: ("198.51.100.7", 6000), 2: ("192.0.2.9", 7000)}

    def hello(self, token=None, registry=None):
        if registry is None:
            registry = b"".join(slot_digest(self.guests[i]) if i in self.guests else bytes(16)
                                for i in range(1, 8))
        return UP.pack(b"GRRL", 1, 0, HELLO, 0, self.room, token or self.host) + registry

    def packet(self, sender, to, token=None, body=None, room=None):
        if token is None:
            token = self.host if sender == 0 else self.guests[sender]
        body = body if body is not None else bytes([sender]) * INNER
        return UP.pack(b"GRRL", 1, sender, to, 0, room or self.room, token) + body

    def send(self, data, sender):
        return self.relay.handle(data, self.addr[sender])

    def open_room(self):
        # A valid hello is acknowledged so the host knows UDP works.
        self.assertEqual(self.send(self.hello(), 0), [(relay.ACK, self.addr[0])])
        self.assertIn(self.room, self.relay.rooms)

    def browse(self, protocol=25, cursor=0):
        request = relay.PAGE.pack(b"GRLQ", protocol, 0, cursor, 123).ljust(relay.PAGE_BYTES, b"\0")
        [(reply, addr)] = self.send(request, 1)
        self.assertEqual(len(reply), len(request))
        self.assertEqual(addr, self.addr[1])
        magic, game, count, more, nonce = relay.PAGE.unpack_from(reply)
        self.assertEqual((magic, game, nonce), (b"GRLA", protocol, 123))
        self.assertNotIn(self.host, reply)
        return count, more

    def listing(self, key, name=b"ALL MISSIONS RUN", count=2):
        return relay.LISTING.pack(key, name, 25, 1, 1, bytes(12), bytes(16), bytes(48), count)

    def test_lobby_visibility(self):
        self.open_room()
        self.assertEqual(self.browse(), (0, 0))
        for bad in (self.listing(self.room, b"~bad"), self.listing(self.room, count=9),
                    self.listing(bytes(16)), self.listing(self.room)[:-1]):
            self.assertFalse(self.send(self.hello() + bad, 0))
        self.assertEqual(self.browse(), (0, 0))
        self.assertTrue(self.send(self.hello() + self.listing(self.room), 0))
        self.assertEqual(self.browse(), (1, 0))
        self.assertEqual(self.browse(24), (0, 0))
        self.clock.now += relay.LISTING_TTL + 1
        self.assertEqual(self.browse(), (0, 0))

    def test_lobby_pages(self):
        for i in range(10):
            token = secrets.token_bytes(16)
            key = room_id(token)
            packet = UP.pack(b"GRRL", 1, 0, HELLO, 0, key, token) + bytes(REGISTRY) + self.listing(key)
            self.assertTrue(self.relay.handle(packet, ("192.0.2.%d" % (i + 1), 7000)))
        self.assertEqual(self.browse(), (8, 8))
        self.assertEqual(self.browse(cursor=8), (2, 0))

    def test_replaced_seat_no_longer_receives_updates(self):
        self.open_room()
        self.assertTrue(self.send(self.packet(1, 0), 1))
        self.assertTrue(self.send(self.packet(0, 1), 0))
        self.send(self.hello(registry=bytes(REGISTRY)), 0)
        self.assertEqual(self.send(self.packet(0, 1), 0), [])

    def test_guest_reaches_host_and_back(self):
        self.open_room()
        out = self.send(self.packet(1, 0), 1)
        self.assertEqual(len(out), 1)
        payload, target = out[0]
        self.assertEqual(target, self.addr[0])
        self.assertEqual(DOWN.unpack_from(payload), (b"GRRD", 1, 1, 0, 0))
        self.assertEqual(payload[DOWN.size:], bytes([1]) * INNER)
        # The guest's token is not forwarded to the host.
        self.assertNotIn(self.guests[1], payload)
        out = self.send(self.packet(0, 1), 0)
        self.assertEqual(out[0][1], self.addr[1])
        self.assertNotIn(self.host, out[0][0])

    def test_only_the_host_can_open_a_room(self):
        # A guest or stranger cannot create the room, even with a valid shape.
        self.assertEqual(self.send(self.packet(1, 0), 1), [])
        fake = UP.pack(b"GRRL", 1, 0, HELLO, 0, self.room, secrets.token_bytes(16)) + bytes(REGISTRY)
        self.assertEqual(self.send(fake, 0), [])
        self.assertNotIn(self.room, self.relay.rooms)
        # A host data packet before any hello is dropped, not used to create a room.
        self.assertEqual(self.send(self.packet(0, 1), 0), [])
        self.assertNotIn(self.room, self.relay.rooms)

    def test_guest_tokens_are_checked_per_slot(self):
        self.open_room()
        self.send(self.packet(1, 0), 1)
        # Guest 2 cannot take slot 1 or an unregistered slot.
        self.assertEqual(self.relay.handle(self.packet(1, 0, token=self.guests[2]), self.addr[2]), [])
        self.assertEqual(self.relay.handle(self.packet(3, 0, token=self.guests[2]), self.addr[2]), [])
        # Slot 1's route still points at guest 1.
        self.assertEqual(self.relay.rooms[self.room].addresses[1], self.addr[1])
        # A guest cannot pose as the host.
        self.assertEqual(self.relay.handle(self.packet(0, 2, token=self.guests[1]), self.addr[1]), [])

    def test_guests_only_talk_to_the_host(self):
        self.open_room()
        self.send(self.packet(2, 0), 2)
        self.assertEqual(self.send(self.packet(1, 2), 1), [])
        self.assertEqual(self.send(self.packet(1, 1), 1), [])
        guest_hello = UP.pack(b"GRRL", 1, 1, HELLO, 0, self.room, self.guests[1]) + bytes(REGISTRY)
        self.assertEqual(self.send(guest_hello, 1), [])

    def test_malformed_packets(self):
        self.open_room()
        good = self.packet(1, 0)
        oversize = self.packet(1, 0, body=bytes(relay.MAX_INNER + 1))
        for bad in (b"", good[:UP.size], oversize, b"XXXX" + good[4:],
                    good[:4] + bytes([2]) + good[5:], good[:7] + b"\x01" + good[8:],
                    self.packet(9, 0, token=self.guests[1]), self.packet(1, 0, token=bytes(16))):
            self.assertEqual(self.send(bad, 1), [], bad[:12])

    def test_unknown_destination_is_dropped(self):
        self.open_room()
        self.assertEqual(self.send(self.packet(0, 2), 0), [])

    def test_guest_roams_to_new_address(self):
        self.open_room()
        self.send(self.packet(1, 0), 1)
        moved = ("198.51.100.7", 6111)
        self.clock.now += relay.REBIND_IDLE + .1     # the old NAT mapping went silent
        self.relay.handle(self.packet(1, 0), moved)
        self.assertEqual(self.send(self.packet(0, 1), 0)[0][1], moved)

    def test_rate_limit_and_expiry(self):
        self.open_room()
        sent = sum(len(self.send(self.packet(1, 0), 1)) for _ in range(int(relay.BURST) + 50))
        self.assertLessEqual(sent, relay.BURST)
        self.clock.now += 1
        self.assertEqual(len(self.send(self.packet(1, 0), 1)), 1)
        self.clock.now += relay.ROOM_IDLE + 1
        self.relay.expire(self.clock.now)
        self.assertNotIn(self.room, self.relay.rooms)
        self.assertEqual(self.send(self.packet(1, 0), 1), [])

    def test_ipv6_and_mapped_ipv4_addresses(self):
        # A dual-stack socket reports 4-tuples; IPv4 peers appear as ::ffff:a.b.c.d.
        self.addr = {0: ("2001:db8::10", 5000, 0, 0), 1: ("::ffff:198.51.100.7", 6000, 0, 0),
                     2: ("2001:db8::20", 7000, 0, 0)}
        self.open_room()
        self.assertEqual(self.send(self.packet(1, 0), 1)[0][1], self.addr[0])
        self.send(self.packet(2, 0), 2)
        self.assertEqual(self.send(self.packet(0, 1), 0)[0][1], self.addr[1])
        self.assertEqual(self.send(self.packet(0, 2), 0)[0][1], self.addr[2])

    def test_room_code_join_assigns_seats(self):
        # Room code: every seat is registered with the same shared token.
        shared = secrets.token_bytes(16)
        self.guests = {i: shared for i in range(1, 8)}
        self.open_room()
        def join(address):
            data = UP.pack(b"GRRL", 1, relay.JOIN, 0, 0, self.room, shared) + b"j" * INNER
            out = self.relay.handle(data, address)
            # Every accepted seat request is acknowledged first.
            self.assertEqual(out[0], (relay.ACK, address))
            return out[1:]
        a, b = ("198.51.100.7", 6000), ("192.0.2.9", 7000)
        first = join(a)
        self.assertEqual(DOWN.unpack_from(first[0][0])[2], 1)
        self.assertEqual(DOWN.unpack_from(join(b)[0][0])[2], 2)
        # The same address keeps its seat on a repeated join.
        self.assertEqual(DOWN.unpack_from(join(a)[0][0])[2], 1)
        # The host can now reach both seats.
        self.assertEqual(self.relay.handle(self.packet(0, 2), self.addr[0])[0][1], b)
        # Fill the room, then an eighth player gets nothing.
        for port in range(7100, 7105):
            self.assertEqual(len(join(("192.0.2.50", port))), 1)
        self.assertEqual(join(("192.0.2.99", 9999)), [])
        # A silent seat is reused after SEAT_IDLE.
        self.clock.now += relay.SEAT_IDLE + 1
        reused = join(("192.0.2.99", 9999))
        self.assertEqual(len(reused), 1)
        # A wrong token cannot join, and joins cannot target guests.
        bad = UP.pack(b"GRRL", 1, relay.JOIN, 0, 0, self.room, secrets.token_bytes(16)) + b"j" * INNER
        self.assertEqual(self.relay.handle(bad, ("203.0.113.66", 1)), [])
        sideways = UP.pack(b"GRRL", 1, relay.JOIN, 2, 0, self.room, shared) + b"j" * INNER
        self.assertEqual(self.relay.handle(sideways, ("203.0.113.66", 1)), [])

    def test_per_seat_tokens_only_join_their_seat(self):
        self.open_room()
        data = UP.pack(b"GRRL", 1, relay.JOIN, 0, 0, self.room, self.guests[2]) + b"j" * INNER
        out = self.relay.handle(data, ("192.0.2.9", 7000))
        self.assertEqual(out[0][0], relay.ACK)
        self.assertEqual(DOWN.unpack_from(out[1][0])[2], 2)

    def test_join_before_host_is_acknowledged(self):
        self.guests = {1: secrets.token_bytes(16)}
        data = UP.pack(b"GRRL", 1, relay.JOIN, 0, 0, self.room, self.guests[1]) + b"j" * INNER
        self.assertEqual(self.relay.handle(data, ("192.0.2.9", 7000)), [(relay.ACK, ("192.0.2.9", 7000))])
        self.assertEqual(self.relay.rooms, {})

    def test_tcp_and_udp_clients_share_a_room(self):
        # TCP clients use ("tcp/<ip>", port, serial) addresses; routing is the same.
        self.addr[1] = ("tcp/198.51.100.7", 6000, 1)
        self.open_room()
        out = self.send(self.packet(1, 0), 1)
        self.assertEqual(out[0][1], self.addr[0])
        self.assertEqual(self.send(self.packet(0, 1), 0)[0][1], self.addr[1])

    def extra_room(self, host_address, guest_address):
        """Another room with its own host and one guest; returns tokens and id."""
        host, guest = secrets.token_bytes(16), secrets.token_bytes(16)
        room = room_id(host)
        registry = slot_digest(guest) + bytes(REGISTRY - 16)
        hello = UP.pack(b"GRRL", 1, 0, HELLO, 0, room, host) + registry
        self.assertEqual(self.relay.handle(hello, host_address), [(relay.ACK, host_address)])
        return host, guest, room

    def test_source_ip_merges_tcp_and_mapped_addresses(self):
        self.assertEqual(relay.source_ip(("tcp/198.51.100.7", 1, 2)), "198.51.100.7")
        self.assertEqual(relay.source_ip(("::ffff:198.51.100.7", 1, 0, 0)), "198.51.100.7")
        self.assertEqual(relay.source_ip(("198.51.100.7", 1)), "198.51.100.7")
        self.assertEqual(relay.source_ip(("2001:db8::1", 1, 0, 0)), "2001:db8::1")

    def test_rooms_per_ip_evict_the_oldest(self):
        home = ("203.0.113.50", 4000)
        made = []
        for i in range(relay.ROOMS_PER_IP + 2):
            made.append(self.extra_room(home, ("198.51.100.%d" % (i + 1), 6000))[2])
            self.clock.now += 1
        owned = [k for k, r in self.relay.rooms.items() if r.owner == "203.0.113.50"]
        self.assertEqual(len(owned), relay.ROOMS_PER_IP)
        self.assertNotIn(made[0], self.relay.rooms)
        self.assertNotIn(made[1], self.relay.rooms)
        self.assertIn(made[-1], self.relay.rooms)
        # The same machine over TCP counts as the same owner.
        self.extra_room(("tcp/203.0.113.50", 4100, 9), ("198.51.100.99", 6000))
        self.assertNotIn(made[2], self.relay.rooms)
        # Another IP's room is untouched.
        self.open_room()
        self.assertEqual(self.relay.rooms[self.room].owner, "203.0.113.1")

    def test_source_budget_spans_rooms_and_transports(self):
        # One IP hosting four rooms cannot exceed its own budget, even though
        # each seat stays within its per-seat limit.
        home = "203.0.113.60"
        rooms = []
        hosts = [(home, 4000 + i) if i % 2 else ("tcp/" + home, 4000 + i, i) for i in range(4)]
        for i in range(4):
            guest_address = ("198.51.100.%d" % (i + 10), 6000)
            host, guest, room = self.extra_room(hosts[i], guest_address)
            ping = UP.pack(b"GRRL", 1, 1, 0, 0, room, guest) + b"x" * INNER
            self.assertEqual(len(self.relay.handle(ping, guest_address)), 1)
            rooms.append((host, room))
        sent = 0
        per_room = int(relay.BURST) - 5
        for i, (host, room) in enumerate(rooms):
            address = hosts[i]
            packet = UP.pack(b"GRRL", 1, 0, 1, 0, room, host) + b"y" * INNER
            for _ in range(per_room):
                sent += len(self.relay.handle(packet, address))
        self.assertLessEqual(sent, relay.SOURCE_BURST)
        self.assertGreater(sent, relay.SOURCE_BURST - 100)
        # Others are unaffected.
        self.open_room()
        self.assertEqual(len(self.send(self.packet(1, 0), 1)), 1)
        # The budget refills with time.
        self.clock.now += 1
        host, room = rooms[1]
        packet = UP.pack(b"GRRL", 1, 0, 1, 0, room, host) + b"y" * INNER
        self.assertEqual(len(self.relay.handle(packet, (home, 4001))), 1)

    def test_hello_updates_registry(self):
        self.open_room()
        self.send(self.hello(registry=bytes(REGISTRY)), 0)
        self.assertEqual(self.send(self.packet(1, 0), 1), [])

    def test_copied_packet_cannot_move_an_active_seat(self):
        self.open_room()
        thief = ("203.0.113.66", 4444)
        copy = self.packet(1, 0)
        self.assertEqual(self.send(copy, 1)[0][1], self.addr[0])
        self.assertEqual(self.relay.handle(copy, thief), [])
        self.assertEqual(self.send(self.packet(0, 1), 0)[0][1], self.addr[1])   # still the real guest
        # After REBIND_IDLE of silence a new address is accepted (NAT rebinding, TCP switch).
        self.clock.now += relay.REBIND_IDLE + .1
        moved = ("198.51.100.7", 6001)
        self.assertEqual(len(self.relay.handle(self.packet(1, 0), moved)), 1)
        self.assertEqual(self.send(self.packet(0, 1), 0)[0][1], moved)

    def test_fuzz_never_raises_or_leaks(self):
        """Random and mutated packets: no exception, nothing to strangers."""
        self.open_room()
        known = set(self.addr.values())
        rng = random.Random(1234)
        valid = [self.hello(), self.packet(1, 0), self.packet(0, 1), self.packet(2, 0)]
        for i in range(20000):
            if i % 2:
                data = bytes(rng.getrandbits(8) for _ in range(rng.randrange(0, 1500)))
            else:
                data = bytearray(rng.choice(valid))
                for _ in range(rng.randrange(1, 6)):
                    data[rng.randrange(len(data))] = rng.getrandbits(8)
                data = bytes(data[:rng.randrange(1, len(data) + 1)]) if rng.random() < .2 else bytes(data)
            source = rng.choice(list(self.addr.values()) + [("203.0.113.66", rng.randrange(1, 65536))])
            self.clock.now += .001
            for payload, target in self.relay.handle(data, source):
                # Forwarded data reaches only room members; acks go back to the sender.
                self.assertTrue(target in known or (payload == relay.ACK and target == source))
                if payload != relay.ACK:
                    self.assertNotIn(self.host, payload)
                    for token in self.guests.values():
                        self.assertNotIn(token, payload)
        self.assertGreater(self.relay.dropped, 0)


class TcpServerTests(unittest.TestCase):
    """The real TCP listener: framing, bad frames and a stream reply."""

    def test_tcp_framing(self):
        asyncio.run(self.run_tcp())

    async def run_tcp(self):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        task = asyncio.create_task(relay.serve("127.0.0.1", port, 3600, udp=False))
        await asyncio.sleep(.2)
        try:
            host = secrets.token_bytes(16)
            hello = UP.pack(b"GRRL", 1, 0, HELLO, 0, room_id(host), host) + bytes(REGISTRY)
            # Too short, too long, then a valid hello on a new connection.
            for frame in (b"\x00\x05hello", b"\xff\xff" + bytes(100), b"\x00\x00"):
                reader, writer = await asyncio.open_connection("127.0.0.1", port)
                writer.write(frame)
                await writer.drain()
                self.assertEqual(await asyncio.wait_for(reader.read(), 5), b"")   # closed
                writer.close()
            reader, writer = await asyncio.open_connection("127.0.0.1", port)
            # Split across writes: the server must reassemble the frame.
            framed = len(hello).to_bytes(2, "big") + hello
            writer.write(framed[:7])
            await writer.drain()
            await asyncio.sleep(.05)
            writer.write(framed[7:])
            await writer.drain()
            head = await asyncio.wait_for(reader.readexactly(2), 5)
            body = await asyncio.wait_for(reader.readexactly(int.from_bytes(head, "big")), 5)
            self.assertEqual(body, relay.ACK)
            writer.close()
        finally:
            task.cancel()
            try:
                await task
            except asyncio.CancelledError:
                pass


if __name__ == "__main__":
    unittest.main()
