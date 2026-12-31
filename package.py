"""Bundle a tested GhostRunSA build for another PC. Reads local files only.

Every run writes two ZIPs: the full one with the verified V1, SideMissions and
RaceStarts packs, and a no-pack one. Both hold the ASI, checksums, sample
configs and manual installation steps, but no executable. GhostRunPack.exe is
a separate download, written to its own folder only when the tool has changed.
Room INIs from room.py are never included: send each guest their own file.
"""
import argparse
import hashlib
import re
import zipfile
from pathlib import Path

from catalogue import HERE, SAVE, verify_pack
from tools.satrace.practice_pack import verify_practice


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


SETTINGS_INI = """; Optional manual settings. GhostRun > Player settings saves these fields.
[Player]
Name=Player

[Display]
; Percentage of normal opacity for other runners, in steps of 10.
GhostOpacity=100
; HUD size 50-200, opacity 20-100, background 0-100. Steps of 10.
HudSize=100
HudOpacity=100
HudBackground=100
; 0 top left, 1 top right, 2 bottom right, 3 bottom left.
HudCorner=0
; Your character for other runners. 0 CJ, 1 Big Smoke, then in menu order.
GhostCharacter=0
; Your ghost colour for other runners. Hue 0-350 or 360 for the seat colour,
; saturation 0-100, brightness 40-100. Steps of 10.
GhostHue=360
GhostSaturation=70
GhostBrightness=100
; 1 shows ghosts during emotes marked NSFW, 0 hides them.
ShowNsfwEmotes=0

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
    pack_line = ("Copy V1.grpack, SideMissions.grpack and RaceStarts.grpack beside the ASI.\n"
                 "   You can keep all three packs from 0.0.16-alfa or 0.0.17-alfa."
                 if with_pack else
                 "This ZIP omits all save packs. Guests receive the selected save from the host.")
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
or press F10. GTA starts New Game or loads slot 8 automatically and shows
a centered 3, 2, 1, GO! countdown. With no segment, choose a game first
and press F10 during gameplay. When alone, you can skip F9.

Main menu lobby
Choose GhostRun at the bottom right to create or join a room before loading.
Only join trusted rooms. Published files download automatically.
For a New Game activity choose Segment setup > Route, adjust Goal with
Left / Right (Shift for 10), then select Share route.
For a save-based segment, select a save and route, then Share save.
From V1, races, stadiums, Trucking, couriers and Challenges automatically
select the matching practice save. Choose Share pack entry.
Named street and air races launch at the selected venue. The countdown
waits for all runners to reach the starting grid. Any finish position
counts for a named race, 8-Track or Dirt Track. To retry after a crash,
load the same slot 8. The clock keeps running. You can also exit the
vehicle after a failure to return to the marker.
LS, SF and LV Courier each use a dedicated save near the shop.
Select 1 to 4 completed runs. CJ keeps the saved position at GO.
End of the Line parts 1, 2 and 3 have separate splits.
The final table closes after 10 seconds. Choose Show results to reopen it.
For Challenges, choose BMX, NRG-500 or Chiliad under Goal. Get on the
bike after GO. Travel and retries count toward the time.
For Chiliad (custom), open Courses to reorder races or select Race only this.
Personal slots include your current replay.rep if present.
Use the release ZIP for the corrected story, school, race and courier starts.
In Segment setup, move to Route and press Right once from Story to
choose DLC Missions. Select Start 87-89 for Zero, 90-93 for Cesar or
94-99 for Heist. The built-in Save row reads DLC +REP.
For Big Smoke, choose Story > Start > 001 Big Smoke, set Finish and
select Share route. New Game leaves slot 8 and replay.rep untouched.
For Races and schools, set Goal to the school you want. The built-in
V1 save starts near that school. Custom saves keep their own positions.
The Challenge column shows each runner's selected school test. Unlocking
the next test records a split. Passing the school records the final split.
Every built-in save includes an F3 replay (+REP) based on its checkpoint.
  02-07 Big Smoke
  08    OG Loc
  09-28 Life's a Beach
  29-35 Badlands
  36-99 Farewell My Love
Guests receive it in GTA San Andreas User Files. Existing replays are backed up
as replay.rep.<hash>.grbak. Only play files from trusted hosts.
The optional Ghost row is for recordings exported from the pause menu.
Guests: wait for sync. A protected slot 8 must be backed up and freed
before Retry download. Use Players to see the roster and ready marks.
Choose Ready after each sync, including from Esc > GhostRun.
The host chooses Start race or presses F10.
GTA starts New Game or loads slot 8. The countdown waits for everyone.
Back to main menu keeps the room connected.

Custom packs
GhostRunPack.exe is a separate, optional download on the release page.
You only need it to make your own packs, not to play.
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
Taxi, Vigilante, Firefighter, Paramedic, collectible sets, All hotdogs
and 69/70 Unique Stunts use New Game. Start and Reset leave slot 8 and
replay.rep alone. The opening cutscene counts from GO, including skips.
All hotdogs needs one purchase from each of 14 stands and 6 vans.
All collectibles covers 100 tags and 50 each of snapshots, horseshoes
and oysters. The full Unique Stunts goal needs 69 completed and all 70
found in either order. Shorter goals count successful jumps. Trucking
and races still use saves. Shift + Left / Right changes the checkpoint.
Choose Start or Finish for missions, or Goal for Races and schools.
Click Search and type a name or number. Click a match, or press Enter to
browse and Enter to pick. Scroll to change pages.
More settings includes split order and starting conditions.

Alternative race setup during gameplay
1. The host chooses Esc > GhostRun > Segment setup and applies a segment.
   To share a personal save, choose slot 1-7 and Share segment.
2. Guests automatically receive the selected save and any included replay.
   An unrelated or edited save in slot 8 is protected.
3. Synced guests press F9. The host presses F10 to load the segment.
   Enter the first mission normally at GO.

During a race
Use Esc > GhostRun > Ghost and display > Ghost opacity to dim other runners.
The same menu adjusts HUD size, opacity, background and screen corner.
HUD size ranges from 50% to 200%. Choose 100% to match 80% in 0.0.17-alfa.
F6 > Adjust HUD and ghost changes them live and picks how others see you.
Player settings has the same ghost character and colour in the lobby.
Ghost colours match the arrows on the radar and full map.
On foot outside missions after your finish, hold F7. Scroll or press
Up / Down to switch pages. Choose a gesture with the mouse or Left / Right
and release F7. Backspace cancels.
Reset race reloads the same segment for all runners. Stop race releases
controls for free roam and keeps the menu open. After a race finishes,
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
        side = (HERE / "build" / "SideMissions.grpack").read_bytes()
        verify_pack(side, side=True)
        files["SideMissions.grpack"] = side
        practice = (HERE / "build/RaceStarts.grpack").read_bytes()
        verify_practice(practice)
        files["RaceStarts.grpack"] = practice
    files["RELEASE_NOTES.md"] = (HERE / "games/gta-sa/RELEASE_NOTES.md").read_bytes()
    files["README.md"] = (HERE / "games/gta-sa/README.md").read_bytes()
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


def build_tool(output):
    """Write the pack tool under its own hash. Return None if it is already there.

    GhostRunPack.vcxproj links with /Brepro, so rebuilding the same sources in
    the same checkout gives the same bytes and no new release asset.
    """
    tool = (HERE / "build" / "Release" / "GhostRunPack.exe").read_bytes()
    if tool[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunPack.exe is not a PE file")
    path = Path(output) / f"GhostRunPack-{sha256(tool)[:8]}" / "GhostRunPack.exe"
    if path.exists():
        if path.read_bytes() != tool:
            raise ValueError(f"{path} does not match its folder name")
        print(f"Tool     unchanged, keep the released GhostRunPack.exe ({path.parent.name})")
        return None
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(tool)
    print(f"Tool     CHANGED, release this one too: {path}")
    return path


def release_all(output):
    folders = [build(output, include_pack) for include_pack in (True, False)]
    return folders, build_tool(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=HERE / "dist")
    args = parser.parse_args()
    release_all(args.output)
