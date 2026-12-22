"""Make a research copy of a GTA SA 1.0 US save with the race tournament
markers unlocked (phase 1 of games/gta-sa/RACE_TOURNAMENTS.md).

Sets the tournament marker gate G1398 to 1 (see research/phase1-findings.md)
and fixes the save checksum. Optionally sets G86 (driving school passed).
The race scripts themselves are untouched. This skips the game's own unlock
sequence, so it is for testing races only, never for unlock research.

    python tools/satrace/unlock_races.py SOURCE.b "%USERPROFILE%\\Documents\\GTA San Andreas User Files\\GTASAsf5.b"

The output must be a GTASAsf1-8.b name that does not exist yet. Use an
empty personal slot. The source file is only read.
"""
import argparse
import os
import re
import struct
import sys

SIZE = 202752
SECOND_BLOCK = 317
GLOBAL_BASE = 326        # global n is a little-endian int at 326 + 4n
MARKER_GATE = 1398
DRIVING_SCHOOL = 86
STORY_STRAND = 593       # the unlock sequence also requires > 3


def get(data, n):
    return struct.unpack_from("<i", data, GLOBAL_BASE + 4 * n)[0]


def put(data, n, value):
    struct.pack_into("<i", data, GLOBAL_BASE + 4 * n, value)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("source")
    ap.add_argument("output")
    ap.add_argument("--driving-school", action="store_true", help="also mark driving school passed (G86 = 1)")
    args = ap.parse_args()
    if not re.fullmatch(r"GTASAsf[1-8]\.b", os.path.basename(args.output), re.I):
        sys.exit("Output must be named GTASAsf1.b to GTASAsf8.b")
    if os.path.exists(args.output):
        sys.exit(f"{args.output} exists. Choose an empty slot; nothing was written.")
    data = bytearray(open(args.source, "rb").read())
    if len(data) != SIZE or data[:5] != b"BLOCK" or data[SECOND_BLOCK:SECOND_BLOCK + 5] != b"BLOCK":
        sys.exit("Not a GTA SA 1.0 save with the expected layout")
    if sum(data[:-4]) & 0xFFFFFFFF != struct.unpack_from("<I", data, SIZE - 4)[0]:
        sys.exit("Source checksum is wrong")
    print(f"G{STORY_STRAND}={get(data, STORY_STRAND)} G{DRIVING_SCHOOL}={get(data, DRIVING_SCHOOL)} "
          f"G{MARKER_GATE}={get(data, MARKER_GATE)} before")
    if get(data, MARKER_GATE) not in (0, 1):
        sys.exit("Unexpected marker gate value; layout may differ. Nothing written.")
    put(data, MARKER_GATE, 1)
    if args.driving_school:
        put(data, DRIVING_SCHOOL, 1)
    struct.pack_into("<I", data, SIZE - 4, sum(data[:-4]) & 0xFFFFFFFF)
    with open(args.output, "xb") as out:
        out.write(data)
    print(f"Wrote {args.output} with G{MARKER_GATE}=1"
          f"{' and G86=1' if args.driving_school else ''}")


if __name__ == "__main__":
    main()
