"""Build separate GTA III practice packs from GTA3 User Files/Saves."""
import argparse
import hashlib
from pathlib import Path
import re
import struct

BLOCK = 198 * 1024
RECORD = struct.Struct("<40sII32s")
STOCK, TOUGHENED = 0x4364, 0x4A74


def valid(data, script):
    def word(offset):
        return struct.unpack_from("<I", data, offset)[0]

    if (len(data) not in (201820, 201824) or word(68) != 201729 or word(0) < script + 208 or
            data[196:200] != b"SCR\0" or word(192) + 192 != word(0) or
            word(200) + 200 != word(0) or word(204) != script or
            data[208:211] != b"\x02\x00\x01" or word(211) != script or
            sum(data[:-4]) != word(-4)):
        return False
    offset = 0
    for _ in range((len(data) - 201732) // 4):
        if offset > len(data) - 8:
            return False
        size = word(offset)
        if not 0 < size <= 55000 or size % 4:
            return False
        offset += size + 4
    return offset == len(data) - 4


def entries(folder):
    for path in folder.glob("*.b"):
        match = re.fullmatch(r"(?:GTA3sf - )?(\d+)(?:\. | - | )(.+)", path.stem)
        if not match:
            raise ValueError(f"Unknown practice save name: {path}")
        number, title = match.groups()
        # A closing parenthesis between mission names stands for a slash.
        title = re.sub(r"\)(?=[A-Z])", "/", title)
        title = title.replace("Triads and Tribulations", "T&T").replace("Drive Misty For Me", "Drive Misty")
        title = title.replace("glitched firetruck", "firetruck").replace("tank & cruiser in garage", "tank & cruiser")
        yield int(number), title, path


def build(folder, script=STOCK):
    groups = [("", folder)]
    if script == STOCK:
        groups.append(("NR ", folder / "no rockets"))
    index, payload = bytearray(), bytearray()
    names = set()
    for prefix, directory in groups:
        for number, title, path in sorted(entries(directory)):
            name = f"{prefix}{number:02} {title}"
            if len(name) > 39 or name in names or not all(" " <= c < "~" for c in name):
                raise ValueError(f"Invalid or duplicate label: {name}")
            names.add(name)
            data = path.read_bytes()
            if not valid(data, script):
                raise ValueError(f"Invalid or incompatible GTA III save: {path}")
            padded = data.ljust(BLOCK, b"\0")
            index.extend(RECORD.pack(name.encode("ascii"), 0, 0, hashlib.sha256(padded).digest()))
            payload.extend(padded)
    if not 1 <= len(names) <= 256:
        raise ValueError(f"Expected 1 to 256 saves in {folder}")
    return struct.pack("<8sI32s", b"GR3PAK1", len(names), hashlib.sha256(index).digest()) + index + payload


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("saves", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for folder, script, name in [(args.saves, STOCK, "Practice"),
                                 (args.saves / "Toughened", TOUGHENED, "Toughened")]:
        if script == TOUGHENED and not folder.exists():
            continue
        pack = build(folder, script)
        output = args.output / f"{name}.gr3pack"
        output.write_bytes(pack)
        print(f"{output}: {struct.unpack_from('<I', pack, 8)[0]} saves")
