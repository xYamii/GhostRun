"""Bundle a tested GhostRunSA build for another PC. Reads local files only.

The output folder and zip hold the ASI, the verified V1 pack, checksums,
the standalone pack tool, sample configs and manual installation steps. Room
INIs from room.py are never included: send each guest their own file.
"""
import argparse
import hashlib
import json
import re
import struct
import zipfile
from pathlib import Path

from catalogue import replay_catalogue

HERE = Path(__file__).resolve().parent
SAVE = 202752


def sha256(data):
    return hashlib.sha256(data).hexdigest().upper()


def version():
    match = re.search(r'constexpr char modVersion\[\]="([\w.-]+)";',
                      (HERE / "games/gta-sa/Version.h").read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Release version not found in Version.h")
    return match.group(1)


def protocol():
    match = re.search(r"constexpr BYTE protocol=(\d+);", (HERE / "games/gta-sa/Lan.h").read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Protocol constant not found in Lan.h")
    return int(match.group(1))


def verify_pack(data):
    """Verify the GRPACK1 index and each V1 save and replay independently."""
    entries = [json.loads("[" + line[1:-2] + "]")
               for line in (HERE / "games/gta-sa/Checkpoints.inc").read_text(encoding="utf-8").splitlines()
               if line.startswith("{")]
    replays = replay_catalogue()
    header = struct.Struct("<8sI32s")
    record = struct.Struct("<40sII32s")
    offset = header.size + len(entries) * record.size
    if len(entries) != 131 or len(replays) != 5 or len(data) < offset:
        raise ValueError("Invalid V1 catalogue or truncated pack")
    magic, count, checksum = header.unpack_from(data)
    if (magic != b"GRPACK1\0" or count != len(entries) or
            hashlib.sha256(data[header.size:offset]).digest() != checksum):
        raise ValueError("Invalid V1 pack index")
    for i, (alt, number, _, path, digest) in enumerate(entries):
        label, native, reference, checksum = record.unpack_from(data, header.size + i * record.size)
        name = (("Satchel " if alt else "") + Path(path).stem).encode("ascii")[:39]
        end = offset + SAVE + native
        replay = replays.get(number) if not alt else None
        if (label.rstrip(b"\0") != name or reference or bool(native) != bool(replay) or
                hashlib.sha256(data[offset:end]).digest() != checksum or
                hashlib.sha256(data[offset:offset + SAVE]).hexdigest() != digest or
                (replay and hashlib.sha256(data[offset + SAVE:end]).hexdigest() != replay[1])):
            raise ValueError(f"Invalid V1 save or replay for {path}")
        offset = end
    if offset != len(data):
        raise ValueError("Invalid V1 pack length")


SETTINGS_INI = """; Optional manual settings. GhostRun > Player settings saves these fields.
[Player]
Name=Player

[Host]
; For Internet browsing set the same updated relay on every PC.
;Relay=relay.example.com:29571
; LAN room: leave Relay out. Address defaults to this PC's LAN IP.
;Address=192.168.1.25
;Port=29570
"""

EXAMPLE_INI = """; Example only. Generate real files with room.py on the host:
;   python tools/relay/room.py 192.168.1.25 --players 4 --names Jeff,Kacper,Sam,Alex
; Each guest receives only their own guest-N\\GhostRunLAN.ini privately.
; Rename it to GhostRunLAN.ini beside GhostRunSA.asi. Never share keys.
; Internet rooms use the relay instead of Host/Port:
;   python tools/relay/room.py --relay 203.0.113.5:29571 --players 4
; which writes Relay=, RelayRoom= and RelayToken= lines.
[LAN]
Host=192.168.1.25
Port=29570
Slot=1
; Key1=<64 hex characters from room.py>
; Name0=Host
; Name1=You
"""


def install_text(release, proto, asi_hash, with_pack):
    pack_line = ("Copy V1.grpack too for all 131 checkpoints and 5 F3 replays."
                 if with_pack else
                 "This ZIP omits V1.grpack. Only the host or offline player needs it for V1 starts.")
    return f"""GhostRunSA {release}  p{proto}-{asi_hash[:8]}

Check this line in the lower left of the main menu or pause menu.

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
4. Keep any existing GhostRunSA.ini. Start GTA and open GhostRun >
   Player settings. Choose Nickname, type your name and press Enter.
   Use 1-12 ASCII characters without parentheses. Saving creates the
   settings file if needed. Esc cancels a field edit.
5. Load a save or create a lobby from the title screen.

The old GhostRunSA.v1 file is no longer used. Keep it with your backup.
To restore an older build, close GTA and copy your backup files back.
To uninstall, close GTA and remove GhostRunSA.asi. Keep your saves and INIs.
For a network test, choose Esc > GhostRun > Private rooms > Demo room during
gameplay. Resume to see a simulated P2. Choose Leave room to stop.

Solo runs
Create a room as Host and runner. Share a segment, select Start solo
or press F10. GTA loads slot 8 automatically and shows a centered
3, 2, 1, GO! after the verified load. With no segment, choose a game first
and press F10 during gameplay. When alone, you can skip F9.

Main menu lobby
Choose GhostRun at the bottom right to create or join a room before loading.
Only join trusted rooms. Published files download automatically.
For a New Game activity choose Segment setup > Route, adjust Goal with
Left / Right (Shift for 10), then select Share route.
For a save-based segment, select a save and route, then Share save.
For Challenges, choose BMX, NRG-500 or Chiliad under Goal. Use a save
near the bike. Get on after GO. Travel and retries count toward the time.
For Chiliad (custom), open Courses to reorder races or select Race only this.
Personal slots include your current replay.rep if present.
For V1, choose Route and Start. The +REP marker means a built-in F3 replay
is included. Other V1 starts leave the local replay alone and send none.
Guests receive it in GTA San Andreas User Files. Existing replays are backed up
as replay.rep.<hash>.grbak. Only play files from trusted hosts.
The optional Ghost row is for recordings exported from the pause menu.
Guests: wait for sync. A protected slot 8 must be backed up and freed
before Retry download. Use Players to see the roster and ready marks.
Choose Ready once synced. The host chooses Start race or presses F10.
GTA starts New Game or loads slot 8. The countdown waits for everyone.
Back to main menu keeps the room connected.

Custom packs
Drag a folder onto GhostRunPack.exe or double-click it to pick a folder.
Use one .b save per entry. Optional GTA F3 (.rep) and GhostRun (.grr)
files should have the same base name, e.g. Ryder.b, Ryder.rep, Ryder.grr.
You can also use one subfolder per mission with one save and one file
of each replay type. Drag a .grpack onto the tool to verify it.
Place the .grpack beside GhostRunSA.asi. In Segment setup, press Left on
Save from V1. Pick an entry and set the route and goals.
Share pack entry sends only that entry. A packed .rep replaces replay.rep
after backup on all PCs, including the host. Without it, local replay.rep
is untouched and never attached to the entry. Only load trusted packs.

Hosting without racing
Select Role in the lobby or Esc > GhostRun > Lobby options. Choose Host only and share the save
as usual. The host can stay in the lobby. Once all runners are ready,
choose Start race or press F10. See Players for finish times.
This mode supports one to seven runners. Keep the host connected.

Create and browse lobbies
Open GhostRun on the title screen or Esc > GhostRun in gameplay.
Hover and click to select. Right-click goes back. Click arrows to change
values. Use the wheel to turn pages, or navigate with arrows and Enter.
Choose Create lobby, set Name and optionally Password, then Create lobby.
Type or paste with Ctrl+V. Enter saves a field. Esc cancels an edit.
Guests choose Browse lobbies. Select a lobby by name and player count.
A lock means a password is required. Choose Join lobby to accept downloads.
Use Refresh to update player counts. Scroll to browse more lobbies.
The lobby shows runner roles, readiness and round trips to the host.

For Internet browsing set Player settings > Relay on every PC to the same
host and port, for example relay.example.com:29571. Paste with Ctrl+V and
press Enter to save. To restore LAN, select Relay and press Backspace then
Enter. Relay changes apply to the next lobby. Nicknames update immediately.
The server must run the updated tools/relay/relay.py. LAN discovery
needs the same broadcast network. Open lobbies let anyone on that LAN or
relay join and download shared files. Use a unique password for friends.

To stay unlisted, open Private rooms and use Create private room or Join with code.
Reconnect only applies to saved private rooms.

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
Satchel uses alternate V1 saves at San Fierro checkpoints 42-64.
Taxi, Vigilante, Firefighter, Paramedic, LS Courier, collectible sets
and 69/70 Unique Stunts use New Game. Start and Reset leave slot 8 and
replay.rep alone. The opening cutscene counts from GO, including skips.
All collectibles covers 100 tags and 50 each of snapshots, horseshoes
and oysters. The full Unique Stunts goal needs 69 completed and all 70
found in either order. Shorter goals count successful jumps. Trucking
and races still use saves. Shift + Left / Right changes the V1 checkpoint.
Choose Start or Finish, click Search and type a name or number. Click a
match, or press Enter to browse and Enter to pick. Scroll to change pages.
More settings includes Story splits and starting conditions.

Alternative race setup during gameplay
1. The host chooses Esc > GhostRun > Segment setup and applies a segment.
   To share a personal save, choose slot 1-7 and Share segment.
2. Guests automatically receive the selected save and any included replay.
   An unrelated or edited save in slot 8 is protected.
3. Synced guests press F9. The host presses F10 to load the segment.
   Enter the first mission normally at GO.

During a race
Reset race reloads the same segment for all runners. Stop race releases
controls for free roam and keeps the room open. After a race finishes,
the host can choose a new segment immediately. After a failed mission,
reload the same slot 8 to continue with the same clock and splits.
A different save or New Game moves you to WATCH.
When you finish you see your time and place; when everyone is done a
results table appears (F6 closes it).
Internet rooms go through the host's relay: no router port forwarding.

If joining fails
- "CLOCKS DIFFER BY .. S": Windows Settings > Time & language >
  Date & time > Sync now, on both PCs. Clocks must agree within 10 s.
- "NO ANSWER. IS THE HOST ONLINE?": check that the host is still online.
  Refresh the browser or request the newest code for a private room.
- "RELAY NOT ANSWERING": the relay is down or blocked; try again later.
- LAN rooms (no Relay=): the host's Windows Firewall must allow inbound
  UDP 29572 for discovery and UDP 29570 for gameplay on a Private network.
Never port-forward a direct LAN room to the Internet.
See README.md in the repository for the full guide.

GhostRunSA.asi SHA-256
{asi_hash}
"""


def build(output, include_pack):
    proto = protocol()
    release = version()
    asi = (HERE / "build" / "Release" / "GhostRunSA.asi").read_bytes()
    if asi[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunSA.asi is not a PE file")
    if release.encode() + b"\0" not in asi:
        raise ValueError("Rebuild GhostRunSA.asi with the current Version.h")
    asi_hash = sha256(asi)
    files = {"GhostRunSA.asi": asi}
    if include_pack:
        pack = (HERE / "build" / "V1.grpack").read_bytes()
        verify_pack(pack)
        files["V1.grpack"] = pack
    tool = (HERE / "build" / "Release" / "GhostRunPack.exe").read_bytes()
    if tool[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunPack.exe is not a PE file")
    files["GhostRunPack.exe"] = tool
    files["GhostRunLAN.example.ini"] = EXAMPLE_INI.encode()
    files["GhostRunSA.example.ini"] = SETTINGS_INI.encode()
    files["INSTALL.txt"] = install_text(release, proto, asi_hash, include_pack).encode()

    name = f"GhostRunSA-p{proto}-{asi_hash[:8]}"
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
    print(f"Packaged {folder}\nArchive  {archive}\nASI      {asi_hash}")
    return folder


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=HERE / "dist")
    parser.add_argument("--no-pack", action="store_true", help="Leave out V1.grpack")
    args = parser.parse_args()
    build(args.output, not args.no_pack)
