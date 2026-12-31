# GhostRunBM

A base for GhostRun in Hitman: Blood Money. It records your own run of a level
and plays it back as a ghost.

> **Status: not in active development (December 2026).** Races were the goal, but
> runs of this game are played cautiously and few players go for the fastest
> strategies, so live races are a poor fit. There are no online rooms,
> synchronized starts or splits, and none are planned.

To pick it up again, start with [RESEARCH.md](RESEARCH.md). It has the addresses,
the file formats and the steps that are left. Held items were checked against the
running game from outside, but not yet in a played ghost.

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
| F9 | Start recording. Press again to stop and save |
| F10 | Show or hide the ghost |

To change the keys, edit `GhostRunBM.ini` beside the plugin. It is created the
first time the game runs with GhostRun, and changes apply as soon as you save it.
The notice always shows the current keys. If a key name is wrong or both keys are
the same, the notice says so and the default is used.

1. Press F9 in the menu or in a level. The notice shows **REC**.
2. Play the level. A restart starts the recording again, so only the last attempt
   is kept. Loading a save removes what happened after it.
3. The recording is saved on the results screen, or when you press F9.
4. Restart the level. The ghost runs on the level clock, so it pauses with the
   game and starts again with every restart.

The ghost is 47's own model with a cyan glow, in the clothes it was recorded in.
It is visible through walls and does not affect guards, collision or saves. Your
own character is cut out of it, so the ghost never covers you, and it fades
further within 1.5 metres of you. Weapons and items in 47's hands are shown with
their fitted upgrades. Fingers and face are not recorded, so hands keep a relaxed
shape around an item, and moving weapon parts stay still. If the model cannot be read, a plain figure is drawn and the notice
says **simple figure**.

Each recording is a new file in `Documents\GhostRun\Hitman Blood Money`. The
newest one for a level is played. To go back to an older ghost, move the newer
files away. A recording holds up to one hour.
Ghosts from before the real model (`GBG1` files) are skipped, not deleted.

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
executable. The file on disk is packed and cannot be used for this. `--bm-level`
takes unpacked level files, for example `M00_main` with its `.PRM`, `.MAT` and
`.TEX`, and draws 47 from them to `build/bm-model.bmp`.
