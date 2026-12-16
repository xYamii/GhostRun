# GhostRunSA

Win32 local replay preview for GTA San Andreas 1.0 US. Copy the Release
ASI next to gta_sa.exe while the game is closed. Launch through DxWnd
as usual. The plugin checks the US signature and expected Render2dStuff
call before installing its game-thread callback. A conflicting hook at
that call site disables this preview. No network connection is made.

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

Walk away from the starting point before playback. Watch the second HUD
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
Use --satchel to select the alternative route. No automatic mission start
or in-game save selection is implemented.

Checkpoint numbers identify starting saves. Some files represent alternate
setups for the same mission. Satchel overrides numbers 42 through 64 only.
Race.h accepts a separate ordered list of mission identifiers and explicit
start, pass and failure events. The test uses synthetic IDs and millisecond
timestamps. The game adapter still needs to distinguish success from cleanup
after a failed attempt.
