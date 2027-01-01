# GhostRunHL

GhostRun for Half-Life speedruns. It runs beside the official Bunnymod XT (BXT)
and does not replace it.

> **Status: early test build.** It records your runs and races you against your
> own ghost, and shows up to 7 other runners live, with a shared countdown and results.
> See [RESEARCH.md](RESEARCH.md) for the plan.

It supports the **WON** client from the speedrunning package, `-game valve_WON`.
With any other client it stays off.

## Install

1. Close the game.
2. Copy `GhostRunHL.asi` beside `hl.exe`. The game's sound library loads it, so
   there is nothing else to start.
3. Start the game with your usual BXT batch file.

To uninstall, delete `GhostRunHL.asi`.

## The menu

Press **F8** on any map, or type `gr_menu`. F8 is left alone if you already use it.

| Key | Action |
| --- | --- |
| Up, Down, mouse wheel | Move. Page Up and Page Down move faster |
| Enter, left mouse button | Select |
| Left, Right | Change a value |
| Backspace, right mouse button | Back. While typing, the right button cancels |
| F8 | Close |

Esc opens the game's own menu as usual. The game keeps running behind the GhostRun menu. It needs the OpenGL mode.

## Choose a run

**Practice** in the menu starts a run alone. **Run**, when you create a lobby or are in
your own, sets what everyone races. Left and Right change a row, and Enter shows the
whole list.

| Run | Starts | Ends |
| --- | --- | --- |
| Full run | New game | When Nihilanth starts dying |
| Chapter run | At the chapter you pick | On reaching the next chapter |
| Chapter to chapter | At one chapter | On **reaching** another, not finishing it |
| Map to map | At any save, listed by map | On reaching the map you pick |

Any map of the finish chapter counts, and so does a later chapter, for routes that skip
some. The last two can also go on to the end of the game.

Starting with Anomalous Materials is a new game and needs no saves. Every other start
needs a practice save, and **Route** chooses whose. A chapter starts at the first save
your route has in it, which can be up to 40 seconds into a map. Chapters
without a save, such as ones the route skips, are not listed.

Each run has its own best time and ghosts. At the finish GhostRun saves the run and
stops BXT's timer. `gr_restart` starts the same run again. To put it on a key, add
`bind F9 gr_restart` to `userconfig.cfg`: loading a save can undo binds typed in the console.

GhostRun copies the starting save to `SAVE\gr_segment.sav` and loads that. Your own
saves stay as they are.

### Save packs

A route is a pack, or a folder of saves. Put them in a folder named `GhostRunSegments`
beside `hl.exe`. A pack may also lie right beside `GhostRunHL.asi`.

```text
GhostRunSegments\Beg With GEM.grpack
GhostRunSegments\Beg No GEM\SAVE\e1.sav
```

Folder names may use letters without accents, digits, spaces and `-_().+`. Saves
named `e1`, `e2` and so on give the order of the maps. Others, such as `e22-p`, are
only offered as starts of a map to map run.

A pack is a whole route in one `.grpack` file, about a fifth of the size. To make them,
put your route folders in `GhostRunSegments` and type `gr_makepacks`. It makes one pack
per folder and checks every save, in about 10 seconds per route. Use a folder's pack by
moving the folder away: when both are there, the folder is used. Half-Life and GTA packs
are different and do not work in each other's game. Packs need Windows 8 or later.

## Fair runs

GhostRun does not look at your route. Skipping maps, chapters or triggers is fine.
It checks these things, and everyone in the lobby sees the result next to your name:

| Shown | Why | What now |
| --- | --- | --- |
| `CHEATS` | `sv_cheats` was on | The run no longer counts |
| `CHANGED PHYSICS` | `host_framerate`, `sv_gravity` or another movement setting was not at its default | The run no longer counts |
| `LEFT THE RUN` | You typed `map` or `changelevel`, or loaded a save that was not made in this run | Load a save from this run to go on. The clock keeps running |

You cannot get ready with cheats or changed physics. A run that does not count is not
saved as a best time, and its finish is not shown. In a race, typing `map c1a0`
starts you over, but your clock keeps running. `own run` next to a name means a run
that was not started by the countdown.

Dying without a save can make the game start an old map, which shows `LEFT THE RUN`
until you load a save. When a map change is unclear, it counts as fair.

This stops shortcuts between friends, not a determined cheater. Turning `sv_cheats` on
and off within one command, `changelevel2` and changed game files can go unnoticed.
For anything serious, compare demos.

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

The easiest way is the menu. Set the relay address once under **Settings**. Then
**Create a lobby**, or pick one under **Browse lobbies**. A lobby can have a password,
or be left out of the list and joined only with its code. The list shows each lobby's
name, segment and number of runners to everyone who uses that relay. The password
never reaches the relay, but a short one can be guessed by someone who tries many.

The one who created the lobby chooses the run. **Everyone needs the same save pack**, in
their own `GhostRunSegments` folder. GhostRun compares the save itself, so the pack or
folder may have another name. Without the save you cannot get ready. Full runs need no
saves. Everyone also needs the same version of GhostRunHL.

The console does the same for private rooms:

1. One player types `gr_host relay.example.com:29571`, with the address of your
   relay. The room code is now on their clipboard. Later, `gr_host` is enough.
2. They send the code privately. **It works like a password for the room.**
3. The others copy it and type `gr_join` in the console.

You see the runners who are on your map, with their names. The list on the left
shows everyone's map, run time and gap to you. The gap works like the one for your
own ghost. A runner stuck in a load is marked `loading` and stays where they were.

After a crash or restart, `gr_rejoin` enters the last room again.

### Start a race

1. Load any map and choose **Get ready** in the menu, or type `gr_ready`. The list shows who is ready.
2. When everyone connected is ready, all games load the start and stand still there, paused.
3. When the last one has loaded, a 5 second countdown starts by itself. At zero every game
   goes on at the same moment, and so does BXT's timer.

Slow loading gives nobody a head start. A game that has not loaded after 30 seconds is no
longer waited for. It starts when it is ready, and the time it missed counts. Unpausing or
loading something else during the wait loads the start again.

`gr_unready` takes it back and stops the start for everyone, except in the last second of
the countdown. `gr_go` goes on without those who are not ready, or still loading. Runners
who are not ready keep playing undisturbed.

A full game starts with `map c1a0` and BXT's timer. To use your own command instead:
`gr_startcmd "map c1a0;bxt_timer_reset;bxt_timer_start"`. BXT's timer starts again at zero.

The start cannot load from the main menu, and a paused game joins in when you return to
it, if that is within 10 seconds.

### Results

When you finish, your time and place appear on the screen. The others see a short note.
Once everyone has finished or is out, the results show for 20 seconds. To see them again, or
before the race is over, choose **Results** in the lobby or type `gr_results`.

The order follows the run time, which leaves out loading. So someone who arrives after you
can still place ahead, and your place says `so far` until that is settled. You are out of
the race, without a place, if you leave, use cheats or start another run. `gr_restart` starts
your own run, so it also ends your race.

### Relay

The relay is the same `tools/relay/relay.py` the other games use, on the same port.
An older copy must be replaced and restarted for lobbies and the countdown to work. To try it on one PC:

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
| `gr_menu` | Open or close the menu |
| `gr_makepacks` | Make a pack of every route folder |
| `gr_restart` | Start the last segment again |
| `gr_start` | Start a run here, on any map |
| `gr_stop` | End the run and save it |
| `gr_ghost auto` | Race the fastest full run, or else the newest one saved with `gr_stop`, or else the last attempt |
| `gr_ghost last` | Race the last attempt |
| `gr_ghost off` | Record without a ghost |
| `gr_host [relay:port]` | Create a room and copy its code |
| `gr_join` | Join the room whose code is on the clipboard |
| `gr_rejoin` | Enter the last room again |
| `gr_leave` | Leave the room |
| `gr_results` | Show or hide the results of the last race |
| `gr_ready`, `gr_unready` | Say that you are ready, or take it back |
| `gr_go` | Go on without those who are not ready or still loading |
| `gr_startcmd "..."` | Set how a full game starts after the countdown |
| `gr_code` | Copy the room code again |
| `gr_name Anna` | Set your name, up to 12 characters |
| `gr_hud` | Show or hide the text on screen |
| `gr_status` | Print the version, the current run and the room |

Runs are kept in `Documents\GhostRun\Half-Life`, about 4 MB per hour. A ghost only
appears in runs of the same segment, or that start on the same map. Delete a file to forget that run.
`GhostRun.ini` in the same folder holds your name, start command, relay and last room code.

`GhostRunHL.log`, beside the plugin, lists every start, level change, loaded save
and teleport that GhostRun noticed.

## Build and test

```bat
msbuild GhostRunHL.vcxproj /p:Configuration=Release /p:Platform=Win32
python tests/run.py --hl --hl-client path\to\valve_WON\cl_dlls\client.dll
```

The plugin is written to `build/Release/half-life/GhostRunHL.asi`.
