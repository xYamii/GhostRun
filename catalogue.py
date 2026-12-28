"""Generate or check the pinned local NMG catalogues. No game files are modified."""
import argparse
import hashlib
import json
import re
import struct
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
SAVE = 202752
ROOT = HERE / "games/gta-sa/nmg save"
CHECKPOINTS = range(2, 87)
SIDE = range(87, 100)
SIDE_FOLDERS = {"1 Zero": range(87, 90), "2 Cesar": range(90, 94), "3 Heist": range(94, 100)}


def catalogue_file(side):
    return HERE / "games/gta-sa" / ("SideMissions.inc" if side else "Checkpoints.inc")


def replay_catalogue():
    entries = {}
    for line in (HERE / "games/gta-sa/V1Replays.inc").read_text(encoding="utf-8").splitlines():
        if line.startswith("{"):
            first, last, path, digest = json.loads("[" + line[1:-2] + "]")
            if first != len(entries) + 2 or last < first or last > SIDE[-1]:
                raise ValueError("Invalid NMG replay range")
            for number in range(first, last + 1):
                entries[number] = (path, digest)
    if len(entries) != len(CHECKPOINTS) + len(SIDE) or len(set(entries.values())) != 5:
        raise ValueError("Incomplete NMG replay mapping")
    return entries


def school_catalogue():
    path = HERE / "games/gta-sa/Schools.inc"
    rows = [json.loads("[" + line[1:-2] + "]")
            for line in path.read_text(encoding="utf-8").splitlines() if line.startswith("{")]
    if len(rows) != 4 or any(row[1] not in CHECKPOINTS for row in rows):
        raise ValueError("Invalid school catalogue")
    return rows


def verify_pack(data, *, side=False):
    """Verify the GRPACK1 index and each save and replay independently."""
    expected = SIDE if side else CHECKPOINTS
    entries = [json.loads("[" + line[1:-2] + "]")
               for line in catalogue_file(side).read_text(encoding="utf-8").splitlines()
               if line.startswith("{")]
    if [row[1] for row in entries] != list(expected):
        raise ValueError("Invalid checkpoint order")
    if not side:
        entries.extend(school_catalogue())
    replays = replay_catalogue()
    header = struct.Struct("<8sI32s")
    record = struct.Struct("<40sII32s")
    offset = header.size + len(entries) * record.size
    if len(data) < offset:
        raise ValueError("Invalid NMG catalogue or truncated pack")
    magic, count, checksum = header.unpack_from(data)
    if (magic != b"GRPACK1\0" or count != len(entries) or
            hashlib.sha256(data[header.size:offset]).digest() != checksum):
        raise ValueError("Invalid NMG pack index")
    for i, (alt, number, title, path, digest) in enumerate(entries):
        label, native, reference, checksum = record.unpack_from(data, header.size + i * record.size)
        name = (f"{number} {title}" if i < len(expected) else title).encode("ascii")[:39]
        end = offset + SAVE + native
        replay = replays[number]
        if (alt or label.rstrip(b"\0") != name or reference or not native or
                hashlib.sha256(data[offset:end]).digest() != checksum or
                hashlib.sha256(data[offset:offset + SAVE]).hexdigest() != digest or
                hashlib.sha256(data[offset + SAVE:end]).hexdigest() != replay[1]):
            raise ValueError(f"Invalid NMG save or replay for {path}")
        offset = end
    if offset != len(data):
        raise ValueError("Invalid NMG pack length")


def verify_replays(side=False):
    mapping = replay_catalogue()
    required = {mapping[n] for n in (SIDE if side else CHECKPOINTS)}
    found = {p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*.rep")}
    if not {path for path, _ in required} <= found <= {path for path, _ in mapping.values()}:
        raise ValueError("Unexpected or missing NMG replay files")
    for path, digest in required:
        if hashlib.sha256((ROOT / path).read_bytes()).hexdigest() != digest:
            raise ValueError(f"NMG replay mismatch for {path}")


def catalogue(side=False):
    entries = {}
    for path in ROOT.rglob("*.b"):
        rel = path.relative_to(ROOT)
        if len(rel.parts) != 2:
            raise ValueError(f"Unknown route: {rel}")
        if rel.parts[0] in ("Schools", "RaceStarts"):
            continue
        number, name = path.stem.split(" ", 1)
        key = int(number)
        group = SIDE_FOLDERS.get(rel.parts[0])
        if key not in (group or CHECKPOINTS):
            raise ValueError(f"Unexpected checkpoint: {rel}")
        if side != bool(group):
            continue
        data = path.read_bytes()
        if (key in entries or len(data) != SAVE or not data.startswith(b"BLOCK")
                or sum(data[:-4]) != int.from_bytes(data[-4:], "little")):
            raise ValueError(f"Duplicate or invalid checkpoint: {rel}")
        entries[key] = (name.removesuffix("(press F)"), rel.as_posix(), hashlib.sha256(data).hexdigest())

    if not side:
        for _, _, _, rel, digest in school_catalogue():
            if hashlib.sha256((ROOT / rel).read_bytes()).hexdigest() != digest:
                raise ValueError(f"School save mismatch for {rel}")
    expected = set(SIDE if side else CHECKPOINTS)
    if entries.keys() != expected:
        raise ValueError(f"Unexpected or missing checkpoints: {expected ^ entries.keys()}")
    # The supplied files have reversed labels. Sweet's strand ($452) is
    # at 5 in "SG" and 6 in "Cv". Keep the menu order and source files.
    if not side and (entries[11][2], entries[12][2]) == (
        "983dba593e7b082329931464d4fd177922526701d23fb7dc78a8c408a7098aa2",
        "77e962495b592b44ab219b9faf73fe809fe9d7e93c88a522a2cdce5266b698a9",
    ):
        entries[11], entries[12] = ("Sweet's Girl", *entries[12][1:]), ("Cesar Vialpando", *entries[11][1:])
    lines = ["// Generated by catalogue.py from the NMG saves."]
    for number, fields in sorted(entries.items()):
        values = ", ".join(json.dumps(s, ensure_ascii=False) for s in fields)
        lines.append(f"{{false, {number}, {values}}},")
    return "\n".join(lines) + "\n"


def install_save(number, destination):
    side = number in SIDE
    prefix = f"{{false, {number}, "
    for line in catalogue_file(side).read_text(encoding="utf-8").splitlines():
        if line.startswith(prefix):
            name, rel, digest = json.loads("[" + line[len(prefix):-2] + "]")
            source = (ROOT / rel).resolve()
            if not source.is_relative_to(ROOT.resolve()):
                raise ValueError("Invalid catalogue path")
            data = source.read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError("Checkpoint hash mismatch")
            target = Path(destination)
            if not re.fullmatch(r"GTASAsf[1-8]\.b", target.name):
                raise ValueError("Expected a GTA SA slot file from GTASAsf1.b to GTASAsf8.b")
            with target.open("xb") as slot:
                slot.write(data)
            print(f"Installed {name} in {target}")
            return
    raise ValueError("Unknown checkpoint")


def pack(destination, side=False):
    text = catalogue_file(side).read_text(encoding="utf-8")
    if catalogue(side) != text:
        raise SystemExit("NMG saves differ from the pinned catalogue")
    verify_replays(side)
    command = "--build-side" if side else "--build"
    subprocess.run([HERE / "build/Release/GhostRunPack.exe", command, ROOT, destination], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--saves", type=Path, default=ROOT, help="Path to the NMG save directory")
    parser.add_argument("--side", action="store_true", help="Select the Zero, Cesar and Heist pack")
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--write", action="store_true", help="Replace the trusted catalogue")
    actions.add_argument("--pack", metavar="NEW_FILE", help="Build a verified local game save pack")
    actions.add_argument("--install", nargs=2, metavar=("NUMBER", "EMPTY_SLOT_PATH"))
    args = parser.parse_args()
    ROOT = args.saves.resolve()
    if not ROOT.is_dir():
        parser.error(f"Missing NMG saves at {ROOT}. Specify --saves PATH.")
    if args.pack:
        pack(args.pack, args.side)
        raise SystemExit(0)
    if args.install:
        install_save(int(args.install[0]), args.install[1])
        raise SystemExit(0)
    output = catalogue_file(args.side)
    generated = catalogue(args.side)
    verify_replays(args.side)
    if args.write:
        output.write_text(generated, encoding="utf-8")
    elif output.read_text(encoding="utf-8") != generated:
        raise SystemExit("NMG saves differ from the pinned catalogue")
    print("Verified 13 side missions." if args.side else "Verified 85 story saves and 4 school starts.")
