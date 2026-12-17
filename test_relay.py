"""Unit tests for relay.py routing and authentication. Run: python test_relay.py"""
import secrets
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

    def test_hello_updates_registry(self):
        self.open_room()
        self.send(self.hello(registry=bytes(REGISTRY)), 0)
        self.assertEqual(self.send(self.packet(1, 0), 1), [])


if __name__ == "__main__":
    unittest.main()
