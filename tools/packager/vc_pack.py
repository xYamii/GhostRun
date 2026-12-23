"""Build "No SSU.grpack" for GhostRunVC from the No SSU practice saves.

Run from the repository root:
    python tools/packager/vc_pack.py "path/to/GTA Vice City No SSU Saves" "build/No SSU.grpack"
"""
import argparse
import hashlib
import struct
from pathlib import Path

FILE, SAVE = 201828, 202752     # on disk, and padded to whole kilobytes
RECORD = struct.Struct("<40sII32s")
# Run order. Of the saves for one mission, the first is the one Start selects.
SAVES = (
    ("Party - Taxi, lawyer", "01-The Party/Taxi/Taxi@Lawyer.b"),
    ("Party - Taxi, hotel", "01-The Party/Taxi/Taxi@Hotel.b"),
    ("Party - Cabbie, lawyer", "01-The Party/Taxi/Cabbie@Lawyer.b"),
    ("Party - Cabbie, hotel", "01-The Party/Taxi/Cabbie@Hotel.b"),
    ("Party - Cop car, lawyer", "01-The Party/Cop Car/CopCar@Lawyer.b"),
    ("Party - Cop car, hotel", "01-The Party/Cop Car/CopCar@Hotel.b"),
    ("Party - Ambulance, lawyer", "01-The Party/Ambulance/Ambulance@Lawyer.b"),
    ("Party - Ambulance, hospital", "01-The Party/Ambulance/Ambulance@Hospital.b"),
    ("Riot - Shotgun", "02-Riot/RiotWithShotgun.b"),
    ("Riot - Uzi", "02-Riot/RiotWithUzi.b"),
    ("Treacherous Swine", "03-Treacherous Swine/Treacherous Swine@Cortez.b"),
    ("Mall Shootout", "04-Mall Shootout/Mall Shootout@Cortez.b"),
    ("Guardian Angels", "05-Guardian Angels/Guardian Angels@Cortez.b"),
    ("The Chase", "05-The Chase/The Chase@Mansion.b"),
    ("Phnom Penh '86", "06-Phnom Penh '86/Phnom Penh '86@Mansion.b"),
    ("The Fastest Boat", "07-The Fastest Boat/The Fastest Boat@Mansion.b"),
    ("Supply & Demand", "08-Supply & Demand/Supply & Demand@Mansion.b"),
    ("Sir, Yes Sir!", "09-Sir, Yes Sir/Sir, Yes Sir@Cortez.b"),
    ("Death Row", "10-Death Row/Death Row@Malibu.b"),
    ("Rub Out", "11-Rub Out/Rub Out@Marker.b"),
    ("Shakedown", "12-Shakedown/Shakedown@Mansion.b"),
    ("Bar Brawl", "13-Bar Brawl/Bar Brawl@Mansion.b"),
    ("Cop Land", "14-Cop Land/Cop Land@Mansion.b"),
    ("Spilling the Beans", "15-Spilling The Beans/Spilling The Beans@Printworks Buy Marker.b"),
    ("Courier - Instapasses start", "16-Hit The Courier/Hit The Courier - Instapasses Start.b"),
    ("Courier - Instapasses done", "16-Hit The Courier/Hit The Courier - Instapasses Completed.b"),
    ("Cap the Collector", "17-Cap The Collector/Cap The Collector@Printworks.b"),
    ("Keep Your Friends Close", "18-Keep Your Friends Close/Keep Your Friends Close.b"),
    ("Misc - Gate zip", "19-Misc/Gate Zip.b"),
    ("Misc - Heli after Chase", "19-Misc/Heli Drive - After The Chase.b"),
    ("Misc - Heli after Supply", "19-Misc/Heli Drive - After S&D.b"),
    ("Misc - Glitch cars and heli", "19-Misc/Glitch Cars + Heli Drive - After SYS.b"),
    ("Misc - Heli after Death Row", "19-Misc/Heli Drive - After Death Row.b"),
    ("Misc - Buy warp", "19-Misc/BuyWarp-After Shakedown.b"),
)


def build(folder):
    found = {p.relative_to(folder).as_posix() for p in folder.rglob("*.b")}
    if found != {path for _, path in SAVES}:
        raise SystemExit(f"Unexpected or missing saves: {sorted(found ^ {path for _, path in SAVES})}")
    index, payload = b"", b""
    for name, path in SAVES:
        data = (folder / path).read_bytes()
        if (len(data) != FILE or data[236:240] != b"SCR\0" or
                sum(data[:-4]) & 0xFFFFFFFF != int.from_bytes(data[-4:], "little")):
            raise SystemExit(f"Invalid Vice City save: {path}")
        data = data.ljust(SAVE, b"\0")
        if len(name) > 28:
            raise SystemExit(f"Name too long for the menu: {name}")
        index += RECORD.pack(name.encode("ascii"), 0, 0, hashlib.sha256(data).digest())
        payload += data
    return struct.pack("<8sI32s", b"GRPACK1", len(SAVES), hashlib.sha256(index).digest()) + index + payload


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("saves", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    pack = build(args.saves)
    args.output.write_bytes(pack)
    print(f"{args.output}: {len(SAVES)} saves, {len(pack)} bytes, {hashlib.sha256(pack).hexdigest()[:8].upper()}")
