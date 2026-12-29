"""Pack the RaceStarts saves without modifying their contents."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

from catalogue import HERE, ROOT, SAVE


def starts():
    path = HERE / "games/gta-sa/RaceStarts.inc"
    entries = [json.loads("[" + line[1:-2] + "]")
               for line in path.read_text(encoding="utf-8").splitlines() if line.startswith("{")]
    if len(entries) != 7:
        raise ValueError("Expected seven practice starts")
    return entries


def pack_index(entries):
    records = b"".join(struct.pack("<40sII32s", name.encode("ascii"), 0, 0, bytes.fromhex(digest))
                       for name, digest in entries)
    return struct.pack("<8sI32s", b"GRPACK1", len(entries), hashlib.sha256(records).digest()) + records


def verify_practice(data):
    entries = starts()
    index = pack_index(entries)
    if not data.startswith(index) or len(data) != len(index) + len(entries) * SAVE:
        raise ValueError("Incorrect RaceStarts index or length")
    offset = len(index)
    for name, digest in entries:
        save = data[offset:offset + SAVE]
        if (hashlib.sha256(save).hexdigest() != digest or not save.startswith(b"BLOCK") or
                sum(save[:-4]) != int.from_bytes(save[-4:], "little")):
            raise ValueError(f"Invalid practice start for {name}")
        offset += SAVE


def build_pack(folder, target):
    entries = starts()
    # Support the NMG tree and flat folders of exported practice saves.
    def source(name):
        path = folder / f"{name}.b"
        return path if path.is_file() else folder / "RaceStarts" / path.name

    data = pack_index(entries) + b"".join(source(name).read_bytes() for name, _ in entries)
    verify_practice(data)
    target.parent.mkdir(exist_ok=True, parents=True)
    with target.open("xb") as output:
        output.write(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--saves", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path, default=HERE / "dist/RaceStarts.grpack")
    args = parser.parse_args()
    build_pack(args.saves, args.output)
    print(f"Verified {len(starts())} practice saves in {args.output}")
