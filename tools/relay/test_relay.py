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


class TopicTests(unittest.TestCase):
    A, B, C = (bytes([c]) * 8 for c in b"ABC")

    def setUp(self):
        self.clock = Clock()
        self.relay = Relay(clock=self.clock)
        self.token = secrets.token_bytes(16)
        self.cookies = {}
        self.sequence = 0

    def address(self, who):
        return (f"203.0.113.{who}", 5000 + who)

    def subscribe(self, who, *topics, token=None, client=None, address=None, cookie=None):
        token = token or self.token
        address = address or self.address(who)
        client = client or bytes([who]) * 8
        room = relay.hashlib.sha256(b"ghostrun topic room" + token).digest()[:16]
        head = relay.TOPIC_UP.pack(b"GRTU", 1, relay.UP_SUBSCRIBE, 0,
                                   cookie or self.cookies.get((address, client), bytes(8)))
        return self.relay.handle(head + relay.SUBSCRIBE.pack(room, token, client) + b"".join(topics), address)

    def join(self, who, *topics, **options):
        address = options.get("address") or self.address(who)
        client = options.get("client") or bytes([who]) * 8
        [(challenge, to)] = self.subscribe(who, *topics, **options)
        self.assertEqual((challenge[5], to, len(challenge)), (relay.DOWN_CHALLENGE, address, 16))
        self.cookies[address, client] = challenge[8:]
        return self.subscribe(who, *topics, **options)

    def publish(self, who, topic, stream=0, sequence=None, cookie=None, body=b"sealed"):
        if sequence is None:
            self.sequence += 1
            sequence = self.sequence
        address = self.address(who)
        head = relay.TOPIC_UP.pack(b"GRTU", 1, relay.UP_PUBLISH, 0,
                                   cookie or self.cookies.get((address, bytes([who]) * 8), bytes(8)))
        packet = relay.UPDATE.pack(topic, sequence, stream, bytes(3)) + body
        return packet, self.relay.handle(head + packet, address)

    def file(self, who, kind, body):
        address = self.address(who)
        return self.relay.handle(relay.TOPIC_UP.pack(b"GRTU", 1, kind, 0, self.cookies[address, bytes([who]) * 8]) + body, address)

    def test_one_file_per_room(self):
        for who in (1, 2, 3):
            self.join(who, self.A)
        name, data = b"savefile", secrets.token_bytes(2500)
        check = relay.STORED.pack(name, len(data))

        def store(who, index, chunk, name=name, size=len(data)):
            return self.file(who, relay.UP_STORE, relay.CHUNK.pack(name, size, index, 0) + chunk)

        def fetch(who, *wanted, name=name):
            return self.file(who, relay.UP_FETCH, name + relay.struct.pack(f"<{len(wanted)}H", *wanted))

        self.assertEqual((fetch(2, 0), store(1, 0, data[:1024])), ([], []))     # nothing announced yet
        [(reply, to)] = self.file(1, relay.UP_CHECK, check)
        self.assertEqual((reply[5], reply[8:20], any(reply[20:]), to), (relay.DOWN_STORED, check, False, self.address(1)))
        store(1, 0, data[:1024])
        store(1, 2, data[2048:])
        store(1, 1, data[1024:2000])                                            # wrong length
        store(2, 1, data[1024:2048])                                            # not the owner
        store(1, 3, b"x")                                                       # past the end
        [(reply, _)] = self.file(1, relay.UP_CHECK, check)
        self.assertEqual(reply[20], 0b101)
        store(1, 1, data[1024:2048])
        replies = fetch(2, 2, 0, 1, 9)
        self.assertEqual(self.kinds(replies), [relay.DOWN_CHUNK] * 3)
        self.assertEqual({relay.CHUNK.unpack_from(p, 8)[2]: p[24:] for p, _ in replies},
                         {0: data[:1024], 1: data[1024:2048], 2: data[2048:]})
        # Another member cannot replace it while its owner is there.
        other = relay.STORED.pack(b"another!", 10)
        [(reply, _)] = self.file(2, relay.UP_CHECK, other)
        self.assertEqual(relay.STORED.unpack_from(reply, 8), (b"another!", 0))
        self.file(1, relay.UP_LEAVE, b"")
        self.assertEqual(len(fetch(3, 0)), 1)                                   # it outlives its owner
        [(reply, _)] = self.file(2, relay.UP_CHECK, other)
        self.assertEqual(relay.STORED.unpack_from(reply, 8), (b"another!", 10))
        self.assertEqual((fetch(3, 0), self.relay.topics.file_bytes), ([], 10))
        self.file(2, relay.UP_LEAVE, b"")
        self.file(3, relay.UP_LEAVE, b"")
        self.assertEqual(self.relay.topics.file_bytes, 0)

    def test_file_limits(self):
        self.join(1, self.A)
        for body in (relay.STORED.pack(b"toolarge", relay.MAX_FILE + 1), relay.STORED.pack(b"empty...", 0), b"short"):
            self.assertEqual(self.file(1, relay.UP_CHECK, body), [])
        self.relay.topics.file_bytes = relay.MAX_FILES_TOTAL
        [(reply, _)] = self.file(1, relay.UP_CHECK, relay.STORED.pack(b"nospace.", 100))
        self.assertEqual(relay.STORED.unpack_from(reply, 8)[1], 0)
        self.relay.topics.file_bytes = 0
        self.file(1, relay.UP_CHECK, relay.STORED.pack(b"thefile.", 1024))
        self.file(1, relay.UP_STORE, relay.CHUNK.pack(b"thefile.", 1024, 0, 0) + bytes(1024))
        fetch = b"thefile." + bytes(2 * relay.MAX_FETCH)
        self.assertEqual(self.file(1, relay.UP_FETCH, fetch + bytes(2)), [])    # too many at once
        sent = sum(len(self.file(1, relay.UP_FETCH, fetch)) for _ in range(50))
        self.assertLessEqual(sent, relay.FILE_RATE)

    def kinds(self, replies):
        return [payload[5] for payload, _ in replies]

    def test_updates_reach_subscribers_only(self):
        for who, topic in ((1, self.A), (2, self.A), (3, self.B)):
            self.assertEqual(self.kinds(self.join(who, topic)), [relay.DOWN_WELCOME])
        body, sent = self.publish(1, self.A)
        self.assertEqual(sent, [(relay.TOPIC_DOWN.pack(b"GRTD", 1, relay.DOWN_UPDATE, 0, 0) + body, self.address(2))])
        self.subscribe(3, self.A, self.B)
        self.assertEqual({to for _, to in self.publish(1, self.A)[1]}, {self.address(2), self.address(3)})
        # A room with another code hears nothing.
        self.join(4, self.A, token=secrets.token_bytes(16))
        self.assertEqual(len(self.publish(1, self.A)[1]), 2)

    def test_last_values_follow_the_runner(self):
        self.join(1)
        self.publish(1, self.A, stream=0)
        self.publish(1, self.B, stream=1)
        newest, _ = self.publish(1, self.C, stream=1)       # changed map
        got = self.join(2, self.A, self.B, self.C)
        self.assertEqual(self.kinds(got), [relay.DOWN_WELCOME] + 2 * [relay.DOWN_UPDATE])
        self.assertEqual(got[2][0][8:], newest)
        self.assertEqual(self.kinds(self.subscribe(2, self.A, self.B, self.C)), [relay.DOWN_WELCOME])
        self.subscribe(2, self.A)
        self.assertEqual(self.kinds(self.subscribe(2, self.A, self.C)), [relay.DOWN_WELCOME, relay.DOWN_UPDATE])

    def test_welcome_carries_the_clock(self):
        [(welcome, _)] = self.join(1)
        self.clock.now += 1.25
        [(later, _)] = self.subscribe(1)
        first, second = (int.from_bytes(w[8:], "little") for w in (welcome, later))
        self.assertEqual((len(welcome), second - first), (16, 1250))

    def test_late_updates_are_dropped(self):
        self.join(1)
        self.join(2, self.A)
        self.assertTrue(self.publish(1, self.A, sequence=5)[1])
        self.assertFalse(self.publish(1, self.A, sequence=5)[1])
        self.assertFalse(self.publish(1, self.A, sequence=4)[1])
        self.assertTrue(self.publish(1, self.A, stream=1, sequence=4)[1])

    def test_addresses_must_prove_themselves(self):
        self.join(1)
        self.assertEqual(self.kinds(self.subscribe(2, self.A, cookie=bytes(range(8)))), [relay.DOWN_CHALLENGE])
        self.publish(2, self.A)
        self.assertEqual(self.publish(1, self.A)[1], [])
        self.join(2, self.A)
        self.assertFalse(self.publish(1, self.A, sequence=900, cookie=b"x" * 8)[1])     # spoofed address
        self.assertTrue(self.publish(1, self.A)[1])

    def test_room_holds_eight(self):
        for who in range(1, 9):
            self.assertEqual(self.kinds(self.join(who, self.A)), [relay.DOWN_WELCOME])
        self.assertEqual(len(self.publish(1, self.A)[1]), 7)
        self.assertEqual(self.kinds(self.join(9, self.A)), [relay.DOWN_FULL])
        leave = relay.TOPIC_UP.pack(b"GRTU", 1, relay.UP_LEAVE, 0, self.cookies[self.address(4), bytes([4]) * 8])
        self.assertEqual(self.relay.handle(leave, self.address(4)), [])
        self.assertEqual(self.kinds(self.subscribe(9, self.A)), [relay.DOWN_WELCOME, relay.DOWN_UPDATE])
        self.clock.now += relay.SEAT_IDLE + 1
        self.assertEqual(self.kinds(self.join(10, self.A)), [relay.DOWN_WELCOME])
        self.relay.expire(self.clock.now)
        [room] = self.relay.topics.rooms.values()
        self.assertEqual(sum(m is not None for m in room.members), 1)
        self.assertEqual(len(self.relay.topics.addresses), 1)
        self.clock.now += relay.SEAT_IDLE + 1
        self.relay.expire(self.clock.now)
        self.assertFalse(self.relay.topics.rooms or self.relay.topics.addresses)

    def test_address_changes(self):
        client, other = bytes([1]) * 8, ("198.51.100.1", 9)
        self.join(1, self.A)
        self.join(2, self.A)
        self.assertEqual(self.join(1, self.A, address=other), [])       # the old address is still active
        self.clock.now += relay.REBIND_IDLE
        self.subscribe(2, self.A)
        self.assertEqual(self.kinds(self.subscribe(1, self.A, address=other)), [relay.DOWN_WELCOME])
        self.assertEqual([to for _, to in self.publish(2, self.A)[1]], [other])
        self.relay.topics.disconnected(other)
        self.assertEqual(self.publish(2, self.A)[1], [])
        third = ("198.51.100.1", 10)
        self.assertEqual(self.kinds(self.join(1, self.A, address=third, client=client)), [relay.DOWN_WELCOME])

    def lobby(self, who, name=b"Friday", segment=b"Blast Pit", game=1, room=None):
        room = room or relay.hashlib.sha256(b"ghostrun topic room" + self.token).digest()[:16]
        body = relay.TOPIC_LISTING.pack(room, name, game, 0, 0, bytes(12), bytes(16), b"s" * 32, segment, 99)
        cookie = self.cookies[self.address(who), bytes([who]) * 8]
        self.assertEqual(self.relay.handle(relay.TOPIC_UP.pack(b"GRTU", 1, relay.UP_LIST, 0, cookie) + body,
                                           self.address(who)), [])

    def lobbies(self, cursor=0, game=1):
        data = relay.TOPIC_UP.pack(b"GRTU", 1, relay.UP_BROWSE, 0, b"request!") + relay.BROWSE.pack(game, 0, cursor)
        [(page, _)] = self.relay.handle(data.ljust(relay.TOPIC_PAGE_BYTES, b"\0"), ("192.0.2.77", 1))
        self.assertEqual((page[5], len(page)), (relay.DOWN_PAGE, relay.TOPIC_PAGE_BYTES))
        request, count, _, more = relay.TOPIC_PAGE.unpack_from(page, 8)
        self.assertEqual(request, b"request!")
        rows = [relay.TOPIC_LISTING.unpack_from(page, 20 + i * relay.TOPIC_LISTING.size) for i in range(count)]
        return [(r[1].rstrip(b"\0"), r[8].rstrip(b"\0"), r[9]) for r in rows], more

    def test_lobbies(self):
        self.join(1)
        self.join(2)
        self.assertEqual(self.lobbies(), ([], 0))
        self.lobby(1)
        self.assertEqual(self.lobbies(), ([(b"Friday", b"Blast Pit", 2)], 0))
        self.assertEqual(self.lobbies(game=2), ([], 0))
        self.lobby(2, name=b"Mine now")                     # only the one who listed it
        self.lobby(1, name=b"bad%s")
        self.lobby(1, room=bytes(16))
        self.assertEqual(self.lobbies()[0][0][0], b"Friday")
        self.lobby(1, segment=b"Xen")
        self.assertEqual(self.lobbies()[0], [(b"Friday", b"Xen", 2)])
        self.clock.now += relay.SEAT_IDLE - 1
        self.subscribe(2)
        self.clock.now += 2
        self.assertEqual(self.lobbies()[0], [(b"Friday", b"Xen", 1)])   # stays while anyone is there
        self.clock.now += relay.SEAT_IDLE
        self.assertEqual(self.lobbies()[0], [])

    def test_lobby_pages(self):
        for who in range(1, 11):
            self.token = bytes([who]) * 16
            self.join(who, token=self.token)
            self.lobby(who, name=b"Room %d" % who)
        first, more = self.lobbies()
        second, end = self.lobbies(cursor=more)
        self.assertEqual((len(first), more, len(second), end), (8, 8, 2, 0))

    def test_limits(self):
        self.join(1)
        self.join(2, self.A)
        sent = sum(len(self.publish(1, self.A)[1]) for _ in range(500))
        self.assertLess(sent, relay.TOPIC_BURST + 1)
        for n in range(20):
            self.join(3, client=bytes([50 + n]) * 8, address=("192.0.2.1", 100 + n), token=secrets.token_bytes(16))
        owned = [r for r in self.relay.topics.rooms.values() if r.owner == "192.0.2.1"]
        self.assertEqual(len(owned), relay.ROOMS_PER_IP)

    def test_fuzz(self):
        self.join(1, self.A)
        random.seed(4)
        for _ in range(5000):
            self.clock.now += 1
            data = b"GRTU" + bytes([random.choice((1, 1, 1, 2)), random.randrange(7), 0, 0]) + \
                random.choice((bytes(8), self.cookies[self.address(1), bytes([1]) * 8])) + \
                random.randbytes(random.randrange(620))
            for payload, _ in self.relay.handle(data, self.address(random.choice((1, 2)))):
                self.assertTrue(payload.startswith(b"GRTD"))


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


class UdpServerTests(unittest.TestCase):
    """Clients that vanish must not stop the relay from serving others."""

    def test_vanished_clients(self):
        asyncio.run(self.run_udp())

    async def run_udp(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        task = asyncio.create_task(relay.serve("127.0.0.1", port, 3600, tcp=False))
        await asyncio.sleep(.2)
        browse = (relay.TOPIC_UP.pack(b"GRTU", relay.TOPIC_VERSION, relay.UP_BROWSE, 0, b"12345678") +
                  relay.BROWSE.pack(1, 0, 0)).ljust(relay.TOPIC_PAGE_BYTES, b"\0")

        def ask(wait):
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
                client.settimeout(3)
                client.sendto(browse, ("127.0.0.1", port))
                return client.recv(2048) if wait else None      # otherwise gone before the reply

        try:
            for _ in range(5):
                ask(False)
                await asyncio.sleep(.02)
            reply = await asyncio.get_running_loop().run_in_executor(None, ask, True)
            self.assertEqual(len(reply), relay.TOPIC_PAGE_BYTES)
        finally:
            task.cancel()
            try:
                await task
            except asyncio.CancelledError:
                pass


if __name__ == "__main__":
    unittest.main()
