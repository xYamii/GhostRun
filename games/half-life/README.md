# GhostRunHL

GhostRun for Half-Life speedruns. It runs beside the official Bunnymod XT (BXT)
and does not replace it.

> **Status: early test build.** It records your runs and races you against your
> own ghost, and shows up to 7 other runners live. There is no shared countdown yet.
> See [RESEARCH.md](RESEARCH.md) for the plan.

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

## Play together

Up to 8 runners share a room through a GhostRun relay. Nobody hosts, so one
player's loads, crashes or slow connection do not affect the others.

1. One player types `gr_host relay.example.com:29571`, with the address of your
   relay. The room code is now on their clipboard. Later, `gr_host` is enough.
2. They send the code privately. **It works like a password for the room.**
3. The others copy it and type `gr_join` in the console.

You see the runners who are on your map, with their names. The list on the left
shows everyone's map, run time and gap to you. The gap works like the one for your
own ghost. A runner stuck in a load is marked `loading` and stays where they were.

After a crash or restart, `gr_rejoin` enters the last room again. Each player starts
their own run; agree on the start by voice for now.

### Relay

The relay is the same `tools/relay/relay.py` the other games use, on the same port.
An older copy must be replaced and restarted. Until then the list shows
`RELAY DOES NOT ANSWER`. To try it on one PC:

```bat
python tools/relay/relay.py --bind 127.0.0.1 --port 29571
```

then `gr_host 127.0.0.1:29571`. A recorded run can act as a second player:

```bat
build\LiveTests.exe bot <room code> "path\to\run.ghl" Anna 600
```

Positions are encrypted. The relay sees addresses and which players share a map,
but not names, maps or positions.

## Console commands

They work once a map has been drawn, so a config that runs at start-up is too early.

| Command | Action |
| --- | --- |
| `gr_start` | Start a run here, on any map |
| `gr_stop` | End the run and save it |
| `gr_ghost auto` | Race the fastest full run, or else the newest one saved with `gr_stop`, or else the last attempt |
| `gr_ghost last` | Race the last attempt |
| `gr_ghost off` | Record without a ghost |
| `gr_host [relay:port]` | Create a room and copy its code |
| `gr_join` | Join the room whose code is on the clipboard |
| `gr_rejoin` | Enter the last room again |
| `gr_leave` | Leave the room |
| `gr_code` | Copy the room code again |
| `gr_name Anna` | Set your name, up to 12 characters |
| `gr_hud` | Show or hide the text on screen |
| `gr_status` | Print the version, the current run and the room |

Runs are kept in `Documents\GhostRun\Half-Life`, about 4 MB per hour. A ghost only
appears in runs that start on the same map. Delete a file to forget that run.
`GhostRun.ini` in the same folder holds your name, relay and last room code.

`GhostRunHL.log`, beside the plugin, lists every start, level change, loaded save
and teleport that GhostRun noticed.

## Build and test

```bat
msbuild GhostRunHL.vcxproj /p:Configuration=Release /p:Platform=Win32
python tests/run.py --hl --hl-client path\to\valve_WON\cl_dlls\client.dll
```

The plugin is written to `build/Release/half-life/GhostRunHL.asi`.
