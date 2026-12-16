# GhostRunSA

Win32 local replay and LAN preview for GTA San Andreas 1.0 US. Copy the Release
ASI next to gta_sa.exe while the game is closed. Launch through DxWnd
as usual. The plugin checks the US signature and expected Render2dStuff
call before installing its game-thread callback. A conflicting hook at
that call site disables this preview. Networking starts only on F8.

## LAN preview

F8 toggles networking during gameplay. With no GhostRunLAN.ini beside
the ASI, F8 starts a private one-PC test on 127.0.0.1. Walk or drive and
look four world units east for P2. Both players use real encrypted UDP
sockets. Press F8 again to disconnect. F7 hides tags and the HUD. Shift+F7 toggles debug details.

For two to eight PCs on one private IPv4 LAN, the host runs this example
from the repository, substituting their own LAN address and total players.

```powershell
python room.py 192.168.1.25 --players 4
```

1. Install the same GhostRunSA.asi on every PC. The generator prints a
   fresh folder inside rooms. Keep the host folder private. Copy its
   GhostRunLAN.ini beside the host ASI.
2. Give each guest only their own guest-N/GhostRunLAN.ini in private.
   Each guest puts that file beside their ASI. Slot 0 displays as P1,
   guest-1 as P2 and so on. Never share the whole room folder.
3. Load into gameplay, then press F8 on each PC. The host listens on
   the chosen address at UDP 29570 by default. Change it with --port.
   Keep the PCs' clocks within ten seconds of one another. The host
   needs to stay in active gameplay. Leaving, pausing or losing focus
   for two seconds can cause a runner to disappear until updates resume.
4. Check the online count. Runners appear within 200 world units in the
   same area. Try vehicle entry, F1 playback, leaving and rejoining.
   F8 leaves. Rename or move the INI while disconnected to use loopback.

Use a fresh room for each group. Configuration files contain bearer keys.
Each guest has a distinct AES-256-GCM key shared with the host. The host
validates and relays snapshots. Participants can misrepresent their own
state and the host controls relayed data. Freshness uses timestamps with
a ten-second window and a per-runner high-water mark for this connection.
This prototype has no anti-cheat, Internet matchmaking, port forwarding
or public relay. Do not expose it to the Internet.

Position, orientation, area, vehicle entry and compressed CJ transforms
are sent at up to 20 Hz. No files or geometry cross the network. A matching
local vehicle or CJ mesh must be available, otherwise an outline is used.
The LAN renderer keeps its own mesh cache, separate from F5 recordings.
## Practice segments

Run `python catalogue.py --pack build/GhostRunSA.v1` from the repository
after building. The output must be a new file. Copy it beside GhostRunSA.asi
on each PC. The pack contains 131 unmodified V1 checkpoints in catalogue
order. GhostRunSA checks the selected block against the built-in SHA-256
digest before writing. Run the tests from build with the pack present to
exercise slot switching and protection in a temporary directory.

1. In gameplay press F4. Offline and host users can edit the route, first
   checkpoint and finish. Up/Down selects a field, Left/Right changes it,
   and Shift jumps ten entries. This overlay does not pause GTA or
   intercept game controls. Choose a safe place before opening it.
2. F11 prepares slot 8 and publishes a changed segment to connected guests,
   clearing readiness. F4 closes the menu and discards unapplied changes.
   Guests see the host's selection and must press F11 themselves. The
   host sends numbers only. No incoming packet can write a save.
3. F11 will replace slot 8 only if it matches an exact checkpoint in the
   catalogue. An empty slot is created. Unknown saves are left alone.
   Connect with F8 first. Use GTA's Load Game menu to load slot 8 on each machine. A save title
   can be the previous mission, for example Big Smoke for Ryder.
4. Loading the matching slot freezes gameplay immediately. F9 toggles
   readiness. Unreadying or cancelling keeps everyone at the start.
   F10 starts the countdown once all runners are ready. GO releases everyone.
   F8 disconnects and releases the hold. After disconnecting or resetting a
   started race, reload slot 8 before readying up. Offline practice and
   races without a selected checkpoint remain free to move before countdown.
   Enter mission markers normally. F4 shows "Manual finish" for an
   endpoint without a pass key. Mission launch is still manual.

## Automatic splits and standings

During a timed segment P1 through P8 are ranked by completed route
missions, then cumulative time at the latest split. The clock stops
independently for each runner. The demo P2 repeats P1's progress.
The host can reset with Ctrl+F10. Shift+F7 shows the observed mission
script and last pass key while tracking a route.

The 83 entries in Missions.h pair mission threads with GTA's latest
mission passed keys (SCM opcode 0318). The tracker requires the expected
thread before advancing on a changed pass key. Cleanup without a pass
leaves the runner on the same step. Local splits are sampled during
gameplay, so frame rate and LAN delays can affect precision.

Alternate setups for a single pass share one split. The three End of
the Line checkpoints share the last mission pass. Steps 30, 33, 34, 46,
47, 99 and 101 lack a dedicated key. They are skipped between missions
and require manual timing when selected as the finish. Complete the
mapped missions in order. Skipping one can leave the tracker waiting.

## Starting conditions

The F4 menu defaults to Original for every value. Original preserves the
current game state at GO. Left and Right cycle values. From Original,
press Right once for midnight and then Shift+Right three times for 03:00.
Clock steps are one minute or one hour with Shift. Health ranges from
1 to 100, capped at CJ's maximum. Armour ranges from 0 to 100.
Shift changes these in steps of ten. Left from Original selects the maximum.

Weather selects one of the 20 outdoor presets. Local after GO lets GTA
choose subsequent changes. Follow host copies the host's current weather
transition while racing. Local scripts and regional effects can still
change the result. Traffic and gameplay RNG remain independent.

Each guest must confirm a custom setup locally with F4 and F11 before F9.
The start applies once to participating runners at GO. It does not refill
health or reset time after a failed mission. Settings stay in memory and
are not patched into the V1 save pack.

## Ready check and practice clock

Use protocol 6 builds on all PCs. Press F9 to toggle ready. The loopback P2
is automatically ready. When all connected players are ready, P1 can press
F10 to start a three-second countdown. F9 withdraws readiness during the
countdown. A changed roster or withdrawn ready cancels it when the host
observes the change before GO. Ctrl+F10 resets the clock on the host.

The top HUD timer follows host elapsed time between network updates.
Guests can lag by network and frame delay. The clock keeps running through
failures, replay skips and pauses. A separate timer tracks active F5/F6 takes.
Late joiners see WATCH. The countdown freezes local simulation for ready
participants until GO. F9 cancels during the countdown. Escape after GO
still counts against race time, including on guests. A paused or stalled
game may temporarily disappear from other players' screens.

## Local recording

During gameplay use F5 to begin or stop a recording, F6 to play from the
beginning or stop playback, and F7 to toggle the HUD. Recording again
replaces the in-memory take. Closing the game clears it. Sampling targets
20 Hz, limited by rendered frames, with space for about 30 minutes. The
clock includes pauses and time spent away from the game.

GTA retains F1 through F3 and its own replay file. While CReplay reports
playback, the recorder holds the last live pose until gameplay resumes.
Elapsed time continues. An active F6 ghost keeps playing during a local
native replay using the viewer's last live area, with the HUD hidden.
The plugin never samples GTA's temporary player. To check a fade skip, start F5
recording, perform the usual replay skip, move a few steps, then stop
with F5 and review with F6. Check that the native replay path is absent.

Experimental replay crash workaround for the US executable with the
redirected DealWithNewPedPacket at 0x156ED70. Both with and without
GhostRunSA, the Ryder test crashed at 0x45C7D4 reading a null clothing
packet. The guarded call at 0x156EE60 leaves CJ's current descriptor
intact when the packet is missing. GTA still rebuilds the player.
The Ryder test confirmed the guard activated and gameplay resumed.
The guard now runs silently. Check repeated F1
entry and exit, CJ's appearance, and control after returning to play.
Removing the ASI with the game closed disables the workaround.

Walk away from the starting point before playback. Press Shift+F7 and watch the diagnostic HUD
line while the recorded runner is on screen.

- MESH means the preview submitted translucent geometry with depth testing.
- FLAT means the same geometry is drawn without depth testing because the
  expected camera projection was unavailable. It can show through walls.
- WIRE means no drawable triangles were available for this frame.

The local preview copies the main CJ mesh and samples his skeleton while
on foot. When GTA starts a driver or passenger entry task, the target
vehicle is recorded alongside CJ until entry or cancellation. Approaching
a parked car without starting the task does not select it. Vehicle parts
keep their relative transforms from first capture.
The renderer shades the mesh in cyan without the original textures.
No driver, wheel animation or subsequent damage changes are recorded.
Only the area code filters interiors so reused interiors can overlap.
Each recording supports 24 mesh entries and up to 48 MiB of bone transforms.
If the limits are reached, remaining uncached poses use outlines.

Run from the repository root in an x86 Native Tools Command Prompt for VS 2022.

```bat
msbuild GhostRunSA.vcxproj /p:Configuration=Release /p:Platform=Win32
pushd build
cl /nologo /std:c++17 /EHsc /W4 /utf-8 ..\Tests.cpp && Tests.exe
popd
```

Run `python catalogue.py` to verify local saves. It defaults to
`../SpeedrunSilentPatch/SilentPatchSA/2025/V1`. Use `--saves PATH` for
another V1 directory. The build
uses Checkpoints.inc directly. Only use catalogue.py --write after reviewing
a trusted replacement set. To copy a verified save to an empty slot from PowerShell, run

```powershell
python catalogue.py --install 2 "$([Environment]::GetFolderPath('MyDocuments'))\GTA San Andreas User Files\GTASAsf8.b"
```

Checkpoint 2 prepares Ryder and displays Big Smoke in the load menu.
Use --satchel to select the alternative route. F4 provides in-game selection.

Checkpoint numbers identify starting saves. Some files represent alternate
setups for the same mission. Satchel overrides numbers 42 through 64 only.
Race.h accepts a separate ordered list of mission identifiers and explicit
start, pass and failure events. The test uses synthetic IDs and millisecond
timestamps. Missions.h supplies the live observer for the supported US build.
