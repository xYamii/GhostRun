"""Bundle a tested GhostRunHL build for other PCs. Reads local files only.

Writes two ZIPs: one with the save packs from build/packs and one without.
The relay is not included: it runs on a server, see deploy/.
"""
import argparse
import re
import zipfile
from pathlib import Path

from package import HERE, sha256

GAME = HERE / "games/half-life"
PACKS = HERE / "build/packs"


def version():
    match = re.search(r'constexpr char modVersion\[\]="([\w.-]+)";', (GAME / "Version.h").read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Release version not found in Version.h")
    return match.group(1)


def install_text(release, asi_hash, with_packs):
    copy = ("Copy GhostRunHL.asi and the GhostRunSegments folder beside hl.exe."
            if with_packs else
            "Copy GhostRunHL.asi beside hl.exe. This ZIP has no save packs. Full runs\n"
            "   need none. For other runs, keep the packs you have or take the big ZIP.")
    return f"""GhostRunHL {release}  {asi_hash[:8]}

For the WON version of Half-Life from the speedrunning package, started with
Bunnymod XT. It needs the OpenGL mode. Everyone in a lobby needs this same build.

Install
1. Close Half-Life.
2. {copy}
3. Start the game with your usual Bunnymod XT batch file.
4. On any map, press F8. In Settings, set your name and the relay address
   you were given, such as relay.example.com:29571.

Race
1. One player picks Create a lobby and chooses the run. The others pick
   Browse lobbies.
2. Everyone chooses Get ready. All games load the start and wait there.
3. The countdown begins when everyone has loaded. Results show at the end.

To uninstall, delete GhostRunHL.asi. Your own saves are never changed.
README.md has the full guide.

GhostRunHL.asi SHA-256
{asi_hash}
"""


def build(output, with_packs):
    release = version()
    asi = (HERE / "build/Release/half-life/GhostRunHL.asi").read_bytes()
    if asi[:2] != b"MZ":
        raise ValueError("GhostRunHL.asi is not a PE file")
    if release.encode() + b"\0" not in asi:
        raise ValueError("Rebuild GhostRunHL.asi with the current Version.h")
    asi_hash = sha256(asi)
    files = {"GhostRunHL.asi": asi, "README.md": (GAME / "README.md").read_bytes(),
             "INSTALL.txt": install_text(release, asi_hash, with_packs).replace("\n", "\r\n").encode()}
    if with_packs:
        packs = sorted(PACKS.glob("*.grpack"))
        if not packs:
            raise ValueError(f"No packs in {PACKS}")
        for pack in packs:
            data = pack.read_bytes()
            if data[:7] != b"GRPACK2":
                raise ValueError(f"{pack.name} is not a Half-Life pack")
            files[f"GhostRunSegments/{pack.name}"] = data
    files["SHA256SUMS.txt"] = "".join(f"{sha256(data)} *{name}\r\n" for name, data in files.items()).encode()

    name = f"GhostRunHL-{release}-{asi_hash[:8]}" + ("" if with_packs else "-no-packs")
    archive = Path(output) / f"{name}.zip"
    archive.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
        for file, data in files.items():
            z.writestr(f"{name}/{file}", data)
    print(f"{archive}  {archive.stat().st_size / 1e6:.1f} MB")
    return archive


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=HERE / "dist")
    args = parser.parse_args()
    for packs in (True, False):
        build(args.output, packs)
