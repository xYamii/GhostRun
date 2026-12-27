"""Rebuild RaceStarts from released packs without reading any personal slots.

Run from the repository root after building Release:
    python -m tools.satrace.practice_pack
"""
import hashlib
import struct
import subprocess
import tempfile
from pathlib import Path

from catalogue import HERE, SAVE, verify_pack
from .unlock_races import GLOBAL_BASE, MARKER_GATE, put


def checkpoint(pack):
    verify_pack(pack)
    record = struct.Struct("<40sII32s")
    count = struct.unpack_from("<I", pack, 8)[0]
    offset = 44 + count * record.size
    for i in range(count):
        name, native, reference, _ = record.unpack_from(pack, 44 + i * record.size)
        if name.rstrip(b"\0") == b"59 N.O.E.":
            data = pack[offset:offset + SAVE]
            # The block offsets and mission state below are specific to this save.
            if hashlib.sha256(data).hexdigest() != "e5b667fc54662134115be7ca5d4aa01fa38bf5dc6e8b0c2ad7afbee925e1b12f":
                raise ValueError("Unexpected checkpoint 59")
            return data
        offset += SAVE + native + reference
    raise ValueError("Missing checkpoint 59")


def finish(data):
    struct.pack_into("<I", data, SAVE - 4, sum(data[:-4]) & 0xFFFFFFFF)
    return data


def race_start(pack):
    # The first entry in the original and restored practice packs is the
    # tested tournament save. Pin its bytes independently of the NMG catalogue.
    if pack[:12] == b"GRPACK1\0\x04\0\0\0":
        offset = 44 + 4 * 80
        data = pack[offset:offset + SAVE]
        if hashlib.sha256(data).hexdigest() == "6f86cde458ccf5408182c1bb32dad96d14430144764f206e43f560faac01e08f":
            return data
    raise ValueError("Use build/RaceStarts.grpack from 0.0.11-alfa or the restored release")


CYCLING = 230
MOTORBIKE = 229


def bike_start(source, title, position_global, offset, skill):
    # Both N.O.E. saves are outdoors during the day, before the bike challenges.
    # Block offsets exclude the five-byte BLOCK tags.
    data = bytearray(source)
    info, players, stats = 5, 55095, 123867
    x, y, z = struct.unpack_from("<3f", data, GLOBAL_BASE + 4 * position_global)
    dx, dy, dz = offset
    # Keep CJ clear of the parked bike and the camera behind CJ.
    struct.pack_into("<3f", data, players + 4 + 0x10, x + dx, y + dy, z + dz)
    struct.pack_into("<3f", data, info + 0x70, x + 2 * dx, y + 2 * dy, z + dz + 2)
    struct.pack_into("<i", data, stats + 0x148 + 4 * (skill - 120), 1000)
    struct.pack_into("<100s", data, info + 4, title.encode("ascii"))
    return finish(data)


def build_pack(source, target):
    tool = HERE / "build/Release/GhostRunPack.exe"
    race = race_start((HERE / "build/RaceStarts.grpack").read_bytes())
    # Undo the one marker edit to recover the original checkpoint 72 for Chiliad.
    hill = bytearray(race)
    put(hill, MARKER_GATE, 0)
    target.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "Air races.b").write_bytes(race)
        (root / "Chiliad Challenge.b").write_bytes(
            bike_start(hill, "Chiliad Challenge", 2355, (-2.5, 3, 1.5), CYCLING))
        # GhostRunPack reads the root first. Preserve the original entry order.
        rings = root / "Rings"
        rings.mkdir()
        for title, position, offset, skill in (
            ("BMX Challenge", 2800, (3, 3, 0.75), CYCLING),
            ("NRG-500 Challenge", 2804, (3, 3, 0.2), MOTORBIKE),
        ):
            start = bike_start(source, title, position, offset, skill)
            (rings / (title + ".b")).write_bytes(start)
        subprocess.run([tool, "--build", folder, target], check=True)
    subprocess.run([tool, "--check", target], check=True)


if __name__ == "__main__":
    build_pack(checkpoint((HERE / "build/V1.grpack").read_bytes()), HERE / "dist/RaceStarts.grpack")
