"""Bundle a tested GhostRunSA build for another PC. Reads local files only.

The output folder and zip hold the ASI, the verified V1 pack, checksums,
the standalone pack tool, sample configs and manual installation steps. Room
INIs from room.py are never included: send each guest their own file.
"""
import argparse
import hashlib
import json
import re
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SAVE = 202752


def sha256(data):
    return hashlib.sha256(data).hexdigest().upper()


def protocol():
    match = re.search(r"constexpr BYTE protocol=(\d+);", (HERE / "Lan.h").read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Protocol constant not found in Lan.h")
    return int(match.group(1))


def verify_pack(data):
    """Check every block against Checkpoints.inc, in catalogue order."""
    digests = [json.loads("[" + line[1:-2] + "]")[4]
               for line in (HERE / "Checkpoints.inc").read_text(encoding="utf-8").splitlines()
               if line.startswith("{")]
    if len(digests) != 131 or len(data) != SAVE * len(digests):
        raise ValueError("Pack size does not match the 131-entry catalogue")
    for i, digest in enumerate(digests):
        if hashlib.sha256(data[i * SAVE:(i + 1) * SAVE]).hexdigest() != digest:
            raise ValueError(f"Pack block {i} does not match Checkpoints.inc")


SETTINGS_INI = """; Copy to GhostRunSA.ini beside GhostRunSA.asi and set your name.
[Player]
Name=Player

[Host]
; Only the host needs this section. Internet room through relay.py:
;Relay=relay.example.com:29571
; LAN room: leave Relay out. Address defaults to this PC's LAN IP.
;Address=192.168.1.25
;Port=29570
"""

EXAMPLE_INI = """; Example only. Generate real files with room.py on the host:
;   python room.py 192.168.1.25 --players 4 --names Jeff,Kacper,Sam,Alex
; Each guest receives only their own guest-N\\GhostRunLAN.ini privately.
; Rename it to GhostRunLAN.ini beside GhostRunSA.asi. Never share keys.
; Internet rooms use the relay instead of Host/Port:
;   python room.py --relay 203.0.113.5:29571 --players 4
; which writes Relay=, RelayRoom= and RelayToken= lines.
[LAN]
Host=192.168.1.25
Port=29570
Slot=1
; Key1=<64 hex characters from room.py>
; Name0=Host
; Name1=You
"""


def install_text(proto, asi_hash, with_pack):
    pack_line = ("Copy GhostRunSA.v1 too for the 131 included V1 checkpoints."
                 if with_pack else
                 "This ZIP omits the V1 pack. Use custom saves or add GhostRunSA.v1 separately.")
    return f"""GhostRunSA protocol {proto}
==========================

For GTA San Andreas 1.0 US (the original, not the Definitive Edition or
the Steam/Rockstar Launcher versions). Every player needs this same build.

Install by hand
1. Close GTA San Andreas.
2. Open your GTA San Andreas folder (the one with gta_sa.exe).
   You need an ASI loader there. If you already use SilentPatch or other
   .asi mods, you have one. If not, install "Ultimate ASI Loader" first
   (its readme says which file name to use).
3. Back up older copies before replacing them. Copy GhostRunSA.asi
   into the GTA folder. {pack_line}
4. Keep your existing GhostRunSA.ini. On a first install, copy
   GhostRunSA.example.ini into the GTA folder as GhostRunSA.ini.
   Edit Name= in Notepad (1-12 ASCII characters, no parentheses).
5. Start the game as usual and load a save. You are done.

To restore an older build, close GTA and copy your backup files back.
To uninstall, close GTA and remove GhostRunSA.asi. Keep your saves and INIs.
For a solo test, choose Esc > GhostRun > Room > Demo room during
gameplay. Resume to see P2 next to you. Choose Leave room to stop.

Main menu lobby
Choose GhostRun at the bottom right to create or join a room before loading.
Only join trusted rooms. Published files download automatically.
Host: choose Segment setup, select a save and route, then Share save.
For V1 and personal slots, sharing includes replay.rep if present.
Guests receive it in GTA San Andreas User Files. Existing replays are backed up
as replay.rep.<hash>.grbak. Only play files from trusted hosts.
The optional Ghost row is for recordings exported from the pause menu.
Guests: wait for sync. A protected slot 8 must be backed up and freed
before Retry download. Use Players to see the roster and ready marks.
Back to main menu keeps the room connected. Load a save manually for now.
Loading clears your vote. Press F9 to ready in game.

Custom packs
Drag a folder onto GhostRunPack.exe or double-click it to pick a folder.
Use one .b save per entry. Optional GTA F3 (.rep) and GhostRun (.grr)
files should have the same base name, e.g. Ryder.b, Ryder.rep, Ryder.grr.
You can also use one subfolder per mission with one save and one file
of each replay type. Drag a .grpack onto the tool to verify it.
Place the .grpack beside GhostRunSA.asi. In Segment setup, press Left on
Save from Checkpoint pack. Pick an entry and set the route and goals.
Share pack entry sends only that entry. A packed .rep replaces replay.rep
after backup on all PCs, including the host. Without it, local replay.rep
is untouched and never attached to the entry. Only load trusted packs.

Hosting without racing
Select Role in the lobby or Esc > GhostRun > Room. Choose Host only and share the save
as usual. The host can stay in the lobby. Only the runners load slot 8
and press F9 in game. Once all runners are ready, choose Start countdown
or press F10. See Players for finish times and Reset race for another run.
This mode supports one to seven runners. Keep the host connected.

Join a friend's room
1. Copy the room code your friend sent you (it starts with GR2-).
2. In GTA, open Esc > GhostRun > Room and
   choose "Join copied room code" with Enter.
3. You see JOINING ROOM..., then your name and JOINED.
   No router or firewall settings are needed.

Host a room yourself (in gameplay, disconnected):
  Host:  set [Host] Relay= (or nothing for LAN), then Esc > GhostRun > Room > "Create new
         room". You host it at once. The room code is copied to the
         clipboard and saved in GhostRunRoomCode.txt ("Copy room code" in
         Room copies it again). Share it privately.
  Guest: copy the code, then Esc > GhostRun > Room > "Join copied room code".

Controls
Esc > GhostRun   above Quit Game in the pause menu
                 room, setup, results, replay export, HUD and Details
F6               quick menu for racing, record, playback and HUD
F9               ready / unready during gameplay
F10              host starts the countdown
F4 opens GhostRun on the title screen only. F3 keeps GTA replay.
If GhostRun is missing from the pause menu, F6 opens the full menu.
Pausing before GO withdraws your vote. Resume and press F9 again.
After GO the race clock keeps running through pauses.
In setup, use Left / Right to change a value and Shift for larger steps.
Use Story splits to select a split, change its mission or move it.

Alternative race setup during gameplay
1. The host chooses Esc > GhostRun > Segment setup and applies a segment.
   To share a personal save, choose slot 1-7 and Share my save.
2. Guests choose Prepare slot 8 for local checkpoints. Personal save
   shares download automatically and include replay.rep when present.
   An unrelated or edited save in slot 8 is protected.
3. Each runner loads slot 8 through GTA and presses F9. The host presses
   F10 to start the countdown. Enter the first mission normally at GO.
When you finish you see your time and place; when everyone is done a
results table appears (F6 closes it).
Internet rooms go through the host's relay: no router port forwarding.

If joining fails
- "CLOCKS DIFFER BY .. S": Windows Settings > Time & language >
  Date & time > Sync now, on both PCs. Clocks must agree within 10 s.
- "NO ANSWER. IS THE HOST ONLINE?": the host must be in the room (Room >
  Reconnect to last room), and you need their newest room code.
- "RELAY NOT ANSWERING": the relay is down or blocked; try again later.
- LAN rooms (no Relay=): the host's Windows Firewall must allow inbound
  UDP 29570 on a Private network.
Never port-forward a direct LAN room to the Internet.
See README.md in the repository for the full guide.

GhostRunSA.asi SHA-256
{asi_hash}
"""


def build(output, include_pack):
    proto = protocol()
    asi = (HERE / "build" / "Release" / "GhostRunSA.asi").read_bytes()
    if asi[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunSA.asi is not a PE file")
    files = {"GhostRunSA.asi": asi}
    if include_pack:
        pack = (HERE / "build" / "GhostRunSA.v1").read_bytes()
        verify_pack(pack)
        files["GhostRunSA.v1"] = pack
    tool = (HERE / "build" / "Release" / "GhostRunPack.exe").read_bytes()
    if tool[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunPack.exe is not a PE file")
    files["GhostRunPack.exe"] = tool
    files["GhostRunLAN.example.ini"] = EXAMPLE_INI.encode()
    files["GhostRunSA.example.ini"] = SETTINGS_INI.encode()
    files["INSTALL.txt"] = install_text(proto, sha256(asi), include_pack).encode()

    name = f"GhostRunSA-p{proto}-{sha256(asi)[:8]}"
    if not include_pack:
        name += "-no-pack"
    folder = Path(output) / name
    folder.mkdir(parents=True, exist_ok=False)
    for file, data in files.items():
        (folder / file).write_bytes(data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
                                    if file.endswith((".txt", ".ini")) else data)
    # SHA256SUMS lists the bytes as written, including CRLF line endings.
    sums = "".join(f"{sha256((folder / f).read_bytes())} *{f}\r\n" for f in files)
    (folder / "SHA256SUMS.txt").write_bytes(sums.encode())
    archive = folder.with_suffix(".zip")
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
        for file in sorted([*files, "SHA256SUMS.txt"]):
            z.write(folder / file, f"{name}/{file}")
    print(f"Packaged {folder}\nArchive  {archive}\nASI      {sha256(asi)}")
    return folder


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=HERE / "dist")
    parser.add_argument("--no-pack", action="store_true", help="Leave out GhostRunSA.v1")
    args = parser.parse_args()
    build(args.output, not args.no_pack)
