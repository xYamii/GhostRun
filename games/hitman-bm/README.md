# GhostRunBM

Early work on GhostRun races for Hitman: Blood Money. This build records your
own run of a level and plays it back as a ghost. Rooms and level starts are not
in yet.

It supports the **Steam version** (build 26089), which speedrunners use. On any
other version it stays off and only passes input through.

## Install

1. Close the game.
2. Copy `dinput8.dll` beside `HitmanBloodMoney.exe`. If another mod already put
   a `dinput8.dll` there, do not overwrite it.

To uninstall, delete that `dinput8.dll`.

## Ghosts

| Key | Action |
| --- | --- |
| F6 | Start recording. Press again to stop and save |
| F7 | Show or hide the ghost |

1. Press F6 in the menu or in a level. The notice shows **REC**.
2. Play the level. A restart starts the recording again, so only the last attempt
   is kept. Loading a save removes what happened after it.
3. The recording is saved on the results screen, or when you press F6.
4. Restart the level. The ghost runs on the level clock, so it pauses with the
   game and starts again with every restart.

The ghost is a see-through cyan figure. It is visible through walls and does not
affect guards, collision or saves. Your own character is cut out of it, so the
ghost never covers you, and it fades further within 1.5 metres of you.

Each recording is a new file in `Documents\GhostRun\Hitman Blood Money`. The
newest one for a level is played. To go back to an older ghost, move the newer
files away. A recording holds up to two hours.

## The injection notice

GhostRun is an injected plugin and always says so. The top left corner shows
**GHOSTRUN INJECTED**, the build ID, the mission, the level clock and the
measured frame rate. The window title ends with `[GhostRun injected]`. Neither
can be turned off, so any recording shows that GhostRun was loaded.

The mission line turns red above 60 fps, the limit for full-game leaderboard runs.

GhostRun is for races. Do not submit runs made with it unless the leaderboard
moderators have agreed to accept them.

## Build and test

```bat
python tests/run.py --bm
```

The plugin is written to `build/Release/hitman-bm/dinput8.dll`. The optional
`--bm-image` checks the signatures against an unpacked memory image of the Steam
executable. The file on disk is packed and cannot be used for this.
