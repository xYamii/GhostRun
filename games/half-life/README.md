# GhostRunHL

GhostRun for Half-Life speedruns. It runs beside the official Bunnymod XT (BXT)
and does not replace it.

> **Status: early test build.** It records your runs and races you against your
> own ghost. There are no rooms or online ghosts yet. See [RESEARCH.md](RESEARCH.md)
> for the plan.

It supports the **WON** client from the speedrunning package, `-game valve_WON`.
With any other client it stays off.

## Install

1. Close the game.
2. Copy `GhostRunHL.asi` beside `hl.exe`. The game's sound library loads it, so
   there is nothing else to start.
3. Start the game with your usual BXT batch file.

To uninstall, delete `GhostRunHL.asi`.

## Race your own ghost

1. Start a run as usual, with a bind that ends in `map c1a0`. Recording starts
   by itself.
2. Restart whenever you like. The attempt you gave up becomes the ghost of the
   next one, if it lasted at least 10 seconds.
3. The run ends and is saved when Nihilanth starts dying, where BXT stops its timer.

The line on the left of the screen shows the run time, the map the ghost is on and
the gap. The gap compares when each of you first reached the latest map. A minus
means you are ahead.

The run time leaves out loading, like BXT's timer, but is measured separately and
can differ by a few tenths of a second. **Use BXT's time for submissions.** Loading
a save never turns the run time back. The ghost jumps where you loaded and waits
nowhere else.

The ghost is a translucent Gordon that fades out when you are close to it. It
exists only on screen, so it has no collision and is not part of saves or demos.
It does not hold weapons yet.

## Console commands

They work once a map has been drawn, so a config that runs at start-up is too early.

| Command | Action |
| --- | --- |
| `gr_start` | Start a run here, on any map |
| `gr_stop` | End the run and save it |
| `gr_ghost auto` | Race the fastest full run, or else the newest one saved with `gr_stop`, or else the last attempt |
| `gr_ghost last` | Race the last attempt |
| `gr_ghost off` | Record without a ghost |
| `gr_hud` | Show or hide the line on screen |
| `gr_status` | Print the version and the current run |

Runs are kept in `Documents\GhostRun\Half-Life`, about 4 MB per hour. A ghost only
appears in runs that start on the same map. Delete a file to forget that run.

`GhostRunHL.log`, beside the plugin, lists every start, level change, loaded save
and teleport that GhostRun noticed.

## Build and test

```bat
msbuild GhostRunHL.vcxproj /p:Configuration=Release /p:Platform=Win32
python tests/run.py --hl --hl-client path\to\valve_WON\cl_dlls\client.dll
```

The plugin is written to `build/Release/half-life/GhostRunHL.asi`.
