"""GhostRun Internet relay prototype. Forwards end-to-end encrypted UDP.

Private and password-protected room keys stay on clients. An open listing
grants guest access to anyone browsing. The relay routes between a room's host
(slot 0) and guests (slots 1-7) by a 128-bit room ID. The room ID commits to
the host's private token, so only the host can open a room. The host's hello
registers a digest of each guest token; guests must present their token.
Idle rooms expire. Run on a VPS with the UDP port open:

    python3 relay.py --port 29571            # IPv6 and IPv4 (dual-stack ::)
    python3 relay.py --bind 0.0.0.0          # IPv4 only

Client -> relay: 40-byte header + inner datagram, or a host hello:
    magic "GRRL", version, from slot, to slot (255 = hello), 0, room[16], token[16]
    hello appends 7 x 16-byte guest token digests (slots 1-7, zero if unused)
    room = SHA-256("ghostrun room" + host token)[:16]
    digest = SHA-256("ghostrun slot" + guest token)[:16]
A guest joining with a room code sends from=255 to=0. The relay gives it
a free seat whose registered digest matches its token (the same address
keeps its seat) and forwards it to the host as that seat.
Relay -> client: 8-byte header + inner datagram
    magic "GRRD", version, from slot, to slot, 0
    A bare header with from=to=255 acknowledges a hello or seat request, so
    clients learn that UDP works.

Limits: each seat 1000 packets/s, each source IP 3000 packets/s across
all its rooms, seats and transports, and at most 8 rooms per IP (a new
room evicts that IP's least recently used one). Invalid packets slow a
source IP to 20 per second.

TCP on the same port carries the same packets, each after a 2-byte
big-endian length. Clients fall back to it when UDP gets no answer, for
example behind a provider that forwards only TCP ports.

Topic rooms (Half-Life) use their own packets on the same port. There is no
host: the relay copies each update to the members subscribed to its topic.
See the Topics class.
"""
import argparse
import asyncio
import hashlib
import hmac
import secrets
import socket
import struct
import sys
import time

VERSION = 1
UP = struct.Struct("<4sBBBB16s16s")
DOWN = struct.Struct("<4sBBBB")
MAX_INNER = 1400        # shared datagram limit
HELLO = 255
JOIN = 255              # sender value for a guest without a seat yet
SLOTS = 8
SEAT_IDLE = 15.0        # a silent seat can be given to a new joiner after this
REBIND_IDLE = 5.0       # a seat moves to a new address only after this much silence
REGISTRY = 16 * (SLOTS - 1)
ROOM_IDLE = 600.0       # seconds without traffic before a room is forgotten
MAX_ROOMS = 512
RATE = 1000.0           # packets per second per (room, slot); covers save transfers
BURST = 2000.0
STRANGER_RATE = 20.0    # invalid packets per second tolerated per source IP
SOURCE_RATE = 3000.0    # valid packets per second per source IP, all rooms and seats
SOURCE_BURST = 6000.0
ROOMS_PER_IP = 8        # rooms one IP may hold; a new one evicts its least recent
ACK = struct.pack("<4sBBBB", b"GRRD", VERSION, 255, 255, 0)
MAX_TCP = 256           # concurrent TCP clients
MAX_TCP_PER_IP = 16
TCP_IDLE = 60.0         # seconds without a frame before a TCP client is closed
TCP_QUEUE = 65536       # bytes queued to one TCP client before packets drop


# Matches core/network/Directory.h. A full-size request bounds the reply.
LISTING = struct.Struct("<16s25sBBB12s16s48sB")
PAGE = struct.Struct("<4sBBHQ")
PAGE_BYTES = PAGE.size + 8 * LISTING.size
LISTING_TTL = 12.0


def valid_listing(raw, room_key):
    identity, name, protocol, locked, relay, _, _, _, count = LISTING.unpack(raw)
    label, end, padding = name.partition(b"\0")
    return (identity == room_key and protocol and locked <= 1 and relay == 1
            and 1 <= count <= SLOTS and end and not any(padding)
            and label.strip() == label and label
            and all(32 <= c <= 125 and c != 37 for c in label))


class Bucket:
    __slots__ = ("tokens", "stamp", "rate", "burst")

    def __init__(self, rate, burst, now):
        self.tokens, self.stamp, self.rate, self.burst = burst, now, rate, burst

    def take(self, now, cost=1):
        self.tokens = min(self.burst, self.tokens + (now - self.stamp) * self.rate)
        self.stamp = now
        if self.tokens < cost:
            return False
        self.tokens -= cost
        return True


def source_ip(address):
    """One key per machine: TCP and UDP, IPv4 and IPv4-mapped IPv6 share it."""
    ip = str(address[0])
    if ip.startswith("tcp/"):
        ip = ip[4:]
    if ip.startswith("::ffff:"):
        ip = ip[7:]
    return ip


def room_id(host_token):
    return hashlib.sha256(b"ghostrun room" + host_token).digest()[:16]


def slot_digest(guest_token):
    return hashlib.sha256(b"ghostrun slot" + guest_token).digest()[:16]


# Topic rooms. Matches core/network/Topics.h.
TOPIC_VERSION = 1
TOPIC_UP = struct.Struct("<4sBBH8s")        # "GRTU", version, kind, 0, cookie
TOPIC_DOWN = struct.Struct("<4sBBBB")       # "GRTD", version, kind, from seat, 0
SUBSCRIBE = struct.Struct("<16s16s8s")      # room, token, client; then 8-byte topics
UPDATE = struct.Struct("<8sIB3s")           # topic, sequence, stream, 0; then sealed payload
UP_SUBSCRIBE, UP_PUBLISH, UP_LEAVE, UP_LIST, UP_BROWSE, UP_STORE, UP_CHECK, UP_FETCH = range(1, 9)
DOWN_CHALLENGE, DOWN_WELCOME, DOWN_UPDATE, DOWN_FULL, DOWN_PAGE, DOWN_STORED, DOWN_CHUNK = range(1, 8)
# One sealed file per room, such as the save everyone starts from.
CHUNK = struct.Struct("<8sIHH")             # file, its size, chunk number, 0; then the bytes
STORED = struct.Struct("<8sI")              # file, its size; a reply adds a bit for every chunk we have
CHUNK_BYTES = 1024
MAX_FILE = 1024 * CHUNK_BYTES
MAX_FILES_TOTAL = 64 * MAX_FILE             # over all rooms
MAX_FETCH = 24                              # chunks per request
FILE_RATE = 400.0                           # chunks per second per member, apart from TOPIC_RATE
# room, name, game, locked, 0, nonce, tag, sealed secret, segment, players
TOPIC_LISTING = struct.Struct("<16s25sBBB12s16s32s32sB")
BROWSE = struct.Struct("<BBH")              # game, 0, cursor; then padding
TOPIC_PAGE = struct.Struct("<8sBBH")        # the request's cookie field, count, 0, next cursor
TOPIC_PAGE_BYTES = TOPIC_DOWN.size + TOPIC_PAGE.size + 8 * TOPIC_LISTING.size
MAX_TOPICS = 16
STREAMS = 4
MAX_UPDATE = 512
TOPIC_RATE = 60.0       # packets per second per member; clients send about 22
TOPIC_BURST = 120.0


def topic_text(raw, required):
    """A zero-terminated name a client can draw, with only zeros after it."""
    text, end, padding = raw.partition(b"\0")
    return (end and not any(padding) and (text or not required) and text.strip() == text
            and all(32 <= c <= 125 and c != 37 for c in text))


class Member:
    def __init__(self, client, now):
        self.client = client
        self.address = None
        self.cookie = b""
        self.last = now
        self.bucket = Bucket(TOPIC_RATE, TOPIC_BURST, now)
        self.files = Bucket(FILE_RATE, FILE_RATE, now)
        self.topics = frozenset()
        self.streams = {}                 # stream: (topic, sequence, packet body)


class StoredFile:
    def __init__(self, name, size, owner):
        self.name, self.size, self.owner = name, size, owner
        self.chunks = [None] * ((size + CHUNK_BYTES - 1) // CHUNK_BYTES)

    def length(self, index):
        return min(CHUNK_BYTES, self.size - index * CHUNK_BYTES)

    def have(self):
        bits = sum(1 << i for i, chunk in enumerate(self.chunks) if chunk is not None)
        return bits.to_bytes(MAX_FILE // CHUNK_BYTES // 8, "little")


class TopicRoom:
    def __init__(self, owner):
        self.owner = owner                # source IP that opened it
        self.members = [None] * SLOTS
        self.listing = b""                # public lobby entry, until the room is empty
        self.lister = b""                 # only the client that listed the room can change it
        self.file = None                  # only its owner can replace it, or anyone once they left


class Topics:
    """Publish and subscribe for small rooms.

    Everyone with the room code is equal. The code gives a token, and the room
    ID is SHA-256("ghostrun topic room" + token)[:16]. Topics are opaque
    8-byte values and payloads are encrypted with a key the relay never sees.

    A member repeats its whole subscription every second, so a lost packet
    repairs itself. Each member has a few numbered streams. The relay keeps
    the newest update of every stream and hands it to new subscribers of its
    topic, so ghosts appear at once after a level change. An update on another
    topic replaces the old one: a runner is never left behind on an old map.

    A member can list its room as a public lobby. The entry holds the room's
    secret, readable by anyone or sealed with a password that the relay never
    sees. A browse request is as large as its reply.

    A room can hold one sealed file. Its owner asks which chunks are missing and
    sends those; the others fetch chunks at their own pace.

    One member's updates reach up to seven others. The cookie proves that an
    address receives its replies, so nobody can aim that at a third party.
    """

    def __init__(self, relay):
        self.relay = relay
        self.rooms = {}
        self.addresses = {}               # address: (room key, seat)
        self.file_bytes = 0
        self.secret = secrets.token_bytes(32)

    def cookie(self, address, client):
        text = repr(tuple(address)).encode() + client
        return hmac.new(self.secret, text, hashlib.sha256).digest()[:8]

    @staticmethod
    def reply(kind, seat=0):
        return TOPIC_DOWN.pack(b"GRTD", TOPIC_VERSION, kind, seat, 0)

    def remove(self, room_key, seat):
        room = self.rooms[room_key]
        self.addresses.pop(room.members[seat].address, None)
        room.members[seat] = None
        if not any(room.members):
            self.file_bytes -= room.file.size if room.file else 0
            del self.rooms[room_key]

    def expire(self, now):
        for key, room in list(self.rooms.items()):
            for seat, member in enumerate(list(room.members)):
                if member and now - member.last > SEAT_IDLE:
                    self.remove(key, seat)

    def disconnected(self, address):
        """A closed TCP connection: its runner may return from a new address."""
        key, seat = self.addresses.pop(address, (None, 0))
        if key is not None:
            self.rooms[key].members[seat].address = None

    def handle(self, data, address, now):
        if not TOPIC_UP.size <= len(data) <= max(TOPIC_UP.size + UPDATE.size + MAX_UPDATE, TOPIC_PAGE_BYTES):
            return self.relay.reject(address, now)
        magic, version, kind, zero, cookie = TOPIC_UP.unpack_from(data)
        body = data[TOPIC_UP.size:]
        if magic != b"GRTU" or version != TOPIC_VERSION or zero:
            return self.relay.reject(address, now)
        if not self.relay.allow_source(address, now):
            self.relay.dropped += 1
            return []
        if kind == UP_SUBSCRIBE:
            return self.subscribe(body, cookie, address, now)
        if kind == UP_BROWSE:
            return self.browse(data, cookie, address, now)
        key, seat = self.addresses.get(address, (None, 0))
        member = self.rooms[key].members[seat] if key is not None else None
        if member is None or not hmac.compare_digest(member.cookie, cookie):
            self.relay.dropped += 1       # for example after a relay restart
            return []
        if kind == UP_LEAVE and not body:
            self.remove(key, seat)
            return []
        if kind == UP_LIST:
            return self.list_room(key, member, body, address, now)
        if kind in (UP_STORE, UP_CHECK, UP_FETCH):
            return self.handle_file(self.rooms[key], member, kind, body, address, now)
        if kind != UP_PUBLISH or not UPDATE.size < len(body) <= UPDATE.size + MAX_UPDATE:
            return self.relay.reject(address, now)
        return self.publish(self.rooms[key], seat, member, body, now)

    def list_room(self, key, member, body, address, now):
        if len(body) != TOPIC_LISTING.size:
            return self.relay.reject(address, now)
        identity, name, game, locked, zero, _, _, _, segment, _ = TOPIC_LISTING.unpack(body)
        if (identity != key or not game or locked > 1 or zero or
                not topic_text(name, True) or not topic_text(segment, False)):
            return self.relay.reject(address, now)
        room = self.rooms[key]
        if room.lister not in (b"", member.client) or not member.bucket.take(now):
            self.relay.dropped += 1
            return []
        room.listing, room.lister = body, member.client
        return []

    def handle_file(self, room, member, kind, body, address, now):
        file = room.file
        if kind == UP_CHECK and len(body) == STORED.size:
            name, size = STORED.unpack(body)
            if not 0 < size <= MAX_FILE:
                return self.relay.reject(address, now)
            if not member.files.take(now):
                return []
            if file is None or (file.name, file.size) != (name, size):
                old = file.size if file else 0
                taken = file and file.owner != member.client and any(m and m.client == file.owner for m in room.members)
                if taken or self.file_bytes - old + size > MAX_FILES_TOTAL:
                    return [(self.reply(DOWN_STORED) + STORED.pack(name, 0) + bytes(MAX_FILE // CHUNK_BYTES // 8), address)]
                self.file_bytes += size - old
                file = room.file = StoredFile(name, size, member.client)
            return [(self.reply(DOWN_STORED) + STORED.pack(name, size) + file.have(), address)]
        if kind == UP_STORE and len(body) > CHUNK.size:
            name, size, index, zero = CHUNK.unpack_from(body)
            if (file is None or (file.name, file.size) != (name, size) or file.owner != member.client or zero or
                    index >= len(file.chunks) or len(body) != CHUNK.size + file.length(index)):
                self.relay.dropped += 1       # for example the room has moved on to another file
                return []
            if member.files.take(now) and file.chunks[index] is None:
                file.chunks[index] = body[CHUNK.size:]
            return []
        count, odd = divmod(len(body) - 8, 2)
        if kind != UP_FETCH or odd or not 0 < count <= MAX_FETCH:
            return self.relay.reject(address, now)
        if file is None or file.name != body[:8] or not member.files.take(now, count):
            self.relay.dropped += 1
            return []
        wanted = [i for i in struct.unpack_from(f"<{count}H", body, 8)
                  if i < len(file.chunks) and file.chunks[i] is not None]
        return [(self.reply(DOWN_CHUNK) + CHUNK.pack(file.name, file.size, i, 0) + file.chunks[i], address)
                for i in wanted]

    def browse(self, data, request, address, now):
        game, zero, cursor = BROWSE.unpack_from(data, TOPIC_UP.size) if len(data) == TOPIC_PAGE_BYTES else (0, 0, 0)
        if not game or zero or cursor >= MAX_ROOMS:
            return self.relay.reject(address, now)
        if not self.relay.allow_browser(address, now):
            self.relay.dropped += 1
            return []
        rows = []
        for room in self.rooms.values():
            players = sum(m is not None and now - m.last <= SEAT_IDLE for m in room.members)
            if room.listing and players and room.listing[41] == game:
                rows.append(room.listing[:-1] + bytes([players]))
        entries = rows[cursor:cursor + 8]
        more = cursor + 8 if cursor + 8 < len(rows) else 0
        page = self.reply(DOWN_PAGE) + TOPIC_PAGE.pack(request, len(entries), 0, more) + b"".join(entries)
        return [(page.ljust(TOPIC_PAGE_BYTES, b"\0"), address)]

    def subscribe(self, body, cookie, address, now):
        listed = len(body) - SUBSCRIBE.size
        if listed < 0 or listed % 8 or listed // 8 > MAX_TOPICS:
            return self.relay.reject(address, now)
        room_key, token, client = SUBSCRIBE.unpack_from(body)
        proof = hashlib.sha256(b"ghostrun topic room" + token).digest()[:16]
        if not any(client) or not any(token) or not hmac.compare_digest(proof, room_key):
            return self.relay.reject(address, now)
        expected = self.cookie(address, client)
        if not hmac.compare_digest(expected, cookie):
            return [(self.reply(DOWN_CHALLENGE) + expected, address)]     # smaller than the request
        old_key, old_seat = self.addresses.get(address, (None, 0))
        if old_key is not None and (old_key != room_key or
                                    self.rooms[old_key].members[old_seat].client != client):
            self.remove(old_key, old_seat)
        room = self.rooms.get(room_key)
        if room is None:
            owner = source_ip(address)
            if len(self.rooms) >= MAX_ROOMS or sum(r.owner == owner for r in self.rooms.values()) >= ROOMS_PER_IP:
                self.expire(now)
                if (len(self.rooms) >= MAX_ROOMS or
                        sum(r.owner == owner for r in self.rooms.values()) >= ROOMS_PER_IP):
                    self.relay.dropped += 1
                    return [(self.reply(DOWN_FULL), address)]
            room = self.rooms[room_key] = TopicRoom(owner)
        seat = next((i for i, m in enumerate(room.members) if m and m.client == client), None)
        if seat is None:
            seat = next((i for i, m in enumerate(room.members)
                         if m is None or now - m.last > SEAT_IDLE), None)
            if seat is None:
                self.relay.dropped += 1
                return [(self.reply(DOWN_FULL), address)]
            if room.members[seat]:
                self.addresses.pop(room.members[seat].address, None)
            room.members[seat] = Member(client, now)
        member = room.members[seat]
        if member.address not in (None, address) and now - member.last < REBIND_IDLE:
            self.relay.dropped += 1
            return []
        if not member.bucket.take(now):
            self.relay.dropped += 1
            return []
        if member.address != address:
            self.addresses.pop(member.address, None)
            self.addresses[address] = (room_key, seat)
            member.address, member.cookie = address, expected
        member.last = now
        topics = frozenset(body[i:i + 8] for i in range(SUBSCRIBE.size, len(body), 8))
        added, member.topics = topics - member.topics, topics
        # The clock lets every member count down to the same moment.
        clock = int(now * 1000).to_bytes(8, "little")
        replies = [(self.reply(DOWN_WELCOME, seat) + clock, address)]
        for other, sender in enumerate(room.members):
            if sender and sender is not member and now - sender.last <= SEAT_IDLE:
                replies += [(self.reply(DOWN_UPDATE, other) + update, address)
                            for topic, _, update in sender.streams.values() if topic in added]
        return replies

    def publish(self, room, seat, member, body, now):
        topic, sequence, stream, zero = UPDATE.unpack_from(body)
        if stream >= STREAMS or any(zero):
            return self.relay.reject(member.address, now)
        known = member.streams.get(stream)
        if not member.bucket.take(now) or (known and sequence <= known[1]):
            self.relay.dropped += 1       # too fast, or older than what we have
            return []
        member.last = now
        member.streams[stream] = (topic, sequence, body)
        packet = self.reply(DOWN_UPDATE, seat) + body
        targets = [m.address for m in room.members
                   if m and m is not member and m.address and topic in m.topics and now - m.last <= SEAT_IDLE]
        self.relay.forwarded += len(targets)
        return [(packet, target) for target in targets]


class Room:
    def __init__(self, now):
        self.digests = [None] * SLOTS     # guest token digests from the host's hello
        self.addresses = [None] * SLOTS
        self.last = [0.0] * SLOTS
        self.buckets = [Bucket(RATE, BURST, now) for _ in range(SLOTS)]
        self.seen = now
        self.listing = b""
        self.owner = None                 # source IP of the host that opened it


class Relay:
    """Pure routing logic. handle() returns (payload, address) pairs to send."""

    def __init__(self, clock=time.monotonic):
        self.rooms = {}
        self.strangers = {}
        self.browsers = {}
        self.sources = {}
        self.clock = clock
        self.forwarded = self.dropped = 0
        self.topics = Topics(self)

    def expire(self, now):
        self.topics.expire(now)
        for room in [r for r, v in self.rooms.items() if now - v.seen > ROOM_IDLE]:
            del self.rooms[room]
        for ip in [i for i, b in self.browsers.items() if now - b.stamp > 60]:
            del self.browsers[ip]
        for ip in [i for i, b in self.strangers.items() if now - b.stamp > 60]:
            del self.strangers[ip]
        for ip in [i for i, b in self.sources.items() if now - b.stamp > 60]:
            del self.sources[ip]

    def reject(self, address, now):
        self.dropped += 1
        bucket = self.strangers.setdefault(source_ip(address), Bucket(STRANGER_RATE, STRANGER_RATE, now))
        bucket.take(now)
        return []

    def allow_source(self, address, now):
        source = self.sources.get(source_ip(address))
        if source is None:
            if len(self.sources) >= 4 * MAX_ROOMS * SLOTS:
                self.expire(now)
            source = self.sources[source_ip(address)] = Bucket(SOURCE_RATE, SOURCE_BURST, now)
        return source.take(now)

    def allow_browser(self, address, now):
        ip = source_ip(address)
        if ip not in self.browsers:
            if len(self.browsers) >= MAX_ROOMS * 4:
                return False
            self.browsers[ip] = Bucket(20, 72, now)
        return self.browsers[ip].take(now)

    def browse(self, data, address, now):
        _, protocol, count, cursor, request = PAGE.unpack_from(data)
        if not protocol or count or cursor >= MAX_ROOMS:
            return self.reject(address, now)
        ip = source_ip(address)
        if ip not in self.browsers:
            if len(self.browsers) >= MAX_ROOMS * 4:
                return self.reject(address, now)
            self.browsers[ip] = Bucket(20, 72, now)
        if not self.browsers[ip].take(now):
            return []
        rows = [r.listing for r in self.rooms.values()
                if r.listing and r.listing[41] == protocol and now - r.last[0] < LISTING_TTL]
        entries = rows[cursor:cursor + 8]
        more = cursor + 8 if cursor + 8 < len(rows) else 0
        head = PAGE.pack(b"GRLA", protocol, len(entries), more, request)
        return [((head + b"".join(entries)).ljust(PAGE_BYTES, b"\0"), address)]

    def handle(self, data, address):
        now = self.clock()
        bucket = self.strangers.get(source_ip(address))
        if bucket and bucket.tokens < 1 and not bucket.take(now):
            self.dropped += 1
            return []
        if data.startswith(b"GRTU"):
            return self.topics.handle(data, address, now)
        if not UP.size < len(data) <= UP.size + MAX_INNER:
            return self.reject(address, now)
        if len(data) == PAGE_BYTES and data.startswith(b"GRLQ"):
            return self.browse(data, address, now)
        magic, version, sender, to, zero, room_key, token = UP.unpack_from(data)
        # The relay is independent of the game protocol: only hellos have a
        # fixed size. Game datagrams are opaque and end-to-end encrypted.
        hello = to == HELLO
        listing = data[UP.size + REGISTRY:] if hello else b""
        if hello and (len(data) < UP.size + REGISTRY or
                      (listing and (len(listing) != LISTING.size or not valid_listing(listing, room_key)))):
            return self.reject(address, now)
        joining = sender == JOIN
        if (magic != b"GRRL" or version != VERSION or zero or (sender >= SLOTS and not joining) or
                (joining and (hello or to != 0)) or
                hello != (to == HELLO) or (hello and sender) or
                (not hello and (to >= SLOTS or to == sender or (sender and to != 0))) or
                not any(token)):
            return self.reject(address, now)
        room = self.rooms.get(room_key)
        if sender == 0:
            if not hmac.compare_digest(room_id(token), room_key):
                return self.reject(address, now)
            if room is None:
                if not hello:
                    self.dropped += 1
                    return []
                ip = source_ip(address)
                owned = [k for k, r in self.rooms.items() if r.owner == ip]
                if len(owned) >= ROOMS_PER_IP:
                    # A host making a new room code: its oldest room goes.
                    del self.rooms[min(owned, key=lambda k: self.rooms[k].seen)]
                if len(self.rooms) >= MAX_ROOMS:
                    self.expire(now)
                    if len(self.rooms) >= MAX_ROOMS:
                        return self.reject(address, now)
                room = self.rooms[room_key] = Room(now)
                room.owner = ip
        elif joining:
            if room is None:
                self.dropped += 1
                return [(ACK, address)]   # UDP works; the host is not online yet
            digest = slot_digest(token)
            allowed = [s for s in range(1, SLOTS)
                       if room.digests[s] is not None and hmac.compare_digest(room.digests[s], digest)]
            if not allowed:
                return self.reject(address, now)
            seat = next((s for s in allowed if room.addresses[s] == address), None)
            if seat is None:
                seat = next((s for s in allowed if room.addresses[s] is None or
                             now - room.last[s] > SEAT_IDLE), None)
            if seat is None:
                self.dropped += 1          # room full
                return [(ACK, address)]
            sender = seat
        else:
            expected = room.digests[sender] if room else None
            if expected is None or not hmac.compare_digest(expected, slot_digest(token)):
                return self.reject(address, now)
        # Tokens travel in clear, so a copied packet must not move an active
        # seat to the copier's address. A real NAT rebinding or a switch to
        # TCP leaves the old address silent first.
        old = room.addresses[sender]
        if old is not None and old != address and now - room.last[sender] < REBIND_IDLE:
            self.dropped += 1
            return []
        if not self.allow_source(address, now) or not room.buckets[sender].take(now):
            self.dropped += 1
            return []
        room.addresses[sender] = address
        room.last[sender] = now
        room.seen = now
        if hello:
            registry = data[UP.size:UP.size + REGISTRY]
            for seat in range(1, SLOTS):
                raw = registry[(seat - 1) * 16:seat * 16]
                digest = raw if any(raw) else None
                if digest != room.digests[seat]:
                    room.addresses[seat] = None
                    room.last[seat] = 0.0
                    room.digests[seat] = digest
            withdrawing = room.listing and not listing
            room.listing = listing
            # The withdrawing host has already closed its receive socket.
            return [] if withdrawing else [(ACK, address)]
        replies = [(ACK, address)] if joining else []
        target = room.addresses[to]
        if target is None:
            self.dropped += 1
            return replies
        self.forwarded += 1
        return replies + [(DOWN.pack(b"GRRD", VERSION, sender, to, 0) + data[UP.size:], target)]


class Server:
    """Delivers relay output over UDP or to TCP clients.

    A TCP client's address is ("tcp/<ip>", port, serial): the first item
    keeps per-IP limits separate from UDP and never equals a UDP address.
    """

    def __init__(self, relay):
        self.relay = relay
        self.udp = None
        self.streams = {}
        self.serial = 0

    def deliver(self, packets):
        for payload, target in packets:
            if target[0].startswith("tcp/"):
                writer = self.streams.get(target)
                if writer is None or writer.transport.get_write_buffer_size() > TCP_QUEUE:
                    self.relay.dropped += 1
                else:
                    writer.write(len(payload).to_bytes(2, "big") + payload)
            elif self.udp is not None:
                self.udp.sendto(payload, target)

    async def client(self, reader, writer):
        peer = writer.get_extra_info("peername")
        ip = str(peer[0]) if peer else "?"
        tag = "tcp/" + ip
        if (len(self.streams) >= MAX_TCP or
                sum(1 for key in self.streams if key[0] == tag) >= MAX_TCP_PER_IP):
            writer.close()
            return
        self.serial += 1
        key = (tag, peer[1] if peer else 0, self.serial)
        self.streams[key] = writer
        sock = writer.get_extra_info("socket")
        if sock is not None:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        try:
            while True:
                head = await asyncio.wait_for(reader.readexactly(2), TCP_IDLE)
                size = int.from_bytes(head, "big")
                if not TOPIC_UP.size <= size <= UP.size + MAX_INNER:
                    break
                data = await asyncio.wait_for(reader.readexactly(size), 10.0)
                self.deliver(self.relay.handle(data, key))
        except (asyncio.IncompleteReadError, asyncio.TimeoutError, ConnectionError, OSError):
            pass
        finally:
            del self.streams[key]
            self.relay.topics.disconnected(key)
            # A disconnected TCP host cannot answer a new join.
            for room in self.relay.rooms.values():
                if room.addresses[0] == key:
                    room.listing = b""
            writer.close()


class Protocol(asyncio.DatagramProtocol):
    def __init__(self, server):
        self.server = server

    def connection_made(self, transport):
        self.server.udp = transport

    def datagram_received(self, data, address):
        self.server.deliver(self.server.relay.handle(data, address))


def ignore_closed_ports(sock):
    """Keep receiving on Windows after a client vanishes.

    Sending to a closed port makes a later receive fail there, and asyncio then
    stops reading: one closed game would silence the relay for everyone.
    """
    if sys.platform != "win32":
        return
    import ctypes
    from ctypes import wintypes
    SIO_UDP_CONNRESET = 0x9800000C
    off, returned = wintypes.BOOL(False), wintypes.DWORD()
    winsock = ctypes.WinDLL("ws2_32", use_last_error=True)
    if winsock.WSAIoctl(ctypes.c_size_t(sock.fileno()), wintypes.DWORD(SIO_UDP_CONNRESET), ctypes.byref(off),
                        ctypes.sizeof(off), None, 0, ctypes.byref(returned), None, None):
        raise OSError(ctypes.get_last_error(), "SIO_UDP_CONNRESET failed")


def open_socket(bind, port, kind=socket.SOCK_DGRAM):
    """Bind UDP or TCP. "::" is dual-stack: IPv6 plus IPv4 as ::ffff:a.b.c.d."""
    family = socket.AF_INET6 if ":" in bind else socket.AF_INET
    sock = socket.socket(family, kind)
    try:
        if kind == socket.SOCK_STREAM:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if family == socket.AF_INET6:
            # Windows defaults to IPv6-only; Linux follows net.ipv6.bindv6only.
            sock.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        if kind == socket.SOCK_DGRAM:
            ignore_closed_ports(sock)
        sock.bind((bind, port))
    except OSError:
        sock.close()
        raise
    sock.setblocking(False)
    return sock


async def serve(bind, port, report, udp=True, tcp=True):
    relay = Relay()
    server = Server(relay)
    loop = asyncio.get_running_loop()
    kinds = ([socket.SOCK_DGRAM] if udp else []) + ([socket.SOCK_STREAM] if tcp else [])
    try:
        socks = [open_socket(bind, port, kind) for kind in kinds]
    except OSError as error:
        if bind != "::":
            raise
        print(f"IPv6 unavailable ({error}); falling back to IPv4 0.0.0.0", flush=True)
        bind = "0.0.0.0"
        socks = [open_socket(bind, port, kind) for kind in kinds]
    closers = []
    for sock in socks:
        if sock.type == socket.SOCK_DGRAM:
            transport, _ = await loop.create_datagram_endpoint(lambda: Protocol(server), sock=sock)
            closers.append(transport)
        else:
            sock.listen(64)
            listener = await asyncio.start_server(server.client, sock=sock)
            closers.append(listener)
    shown = f"[{bind}]" if ":" in bind else bind
    names = "+".join(name for name, on in (("UDP", udp), ("TCP", tcp)) if on)
    print(f"GhostRun relay listening on {shown}:{port} ({names})", flush=True)
    try:
        while True:
            await asyncio.sleep(report)
            relay.expire(relay.clock())
            print(f"rooms={len(relay.rooms)} topic_rooms={len(relay.topics.rooms)} forwarded={relay.forwarded} dropped={relay.dropped} "
                  f"tcp={len(server.streams)}", flush=True)
    finally:
        for closer in closers:
            closer.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bind", default="::", help="Default :: serves IPv6 and IPv4")
    parser.add_argument("--port", type=int, default=29571)
    parser.add_argument("--report", type=float, default=60.0, help="Seconds between status lines")
    parser.add_argument("--no-tcp", action="store_true", help="Serve UDP only")
    parser.add_argument("--no-udp", action="store_true", help="Serve TCP only (testing the fallback)")
    args = parser.parse_args()
    if args.no_tcp and args.no_udp:
        parser.error("choose at most one of --no-tcp and --no-udp")
    try:
        asyncio.run(serve(args.bind, args.port, args.report, not args.no_udp, not args.no_tcp))
    except KeyboardInterrupt:
        pass
