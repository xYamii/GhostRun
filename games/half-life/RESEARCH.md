# Half-Life research

Notes for a GhostRun port, 2026-12-31. Steps 1 to 4 of the suggested order are
done, and live ghosts and the countdown from step 5: see [README.md](README.md). First races are private, with up to 8 players.

Evidence labels:

- **Files**: read from the install in `C:\hl` or computed from its maps.
- **BXT**: read in the BunnymodXT source, commit `3a1a938` (Oct 5 2026).
- **SDK**: read in Valve's Half-Life SDK. The WON DLLs are older builds.
- **Repo**: read in GhostRun's own code.
- **Rules**: speedrun.com API and the linked command whitelist, 2026-12-31.
- **Live**: seen in the running game, in a copy of the package with BXT Sep 19 2026.
- **Open**: an assumption that needs a test in the game.

## Verdict

Feasible, and simpler than San Andreas in two ways: a full-game race needs no
save transfer, and the SDK documents the client interface.

- **Client**: a separate `GhostRunHL.asi` loaded next to the official BXT.
  Do not fork BXT for this.
- **Server**: pub/sub is the right model, but as a small extension of
  `relay.py`, not a general broker such as MQTT, NATS or Redis.
- **Loads**: put a load counter (`epoch`) in every pose. This matters more
  than the choice of server.

## Target

| | |
| --- | --- |
| Launch | `hl.exe -steam -gl -32bpp -game valve_WON -noforcemparms` (Files) |
| Engine | `hw.dll` build 3248, Sep 15 2005, stored encrypted (Files) |
| Client | `valve_WON/cl_dlls/client.dll`, 2001, plain PE, base `0x27000000` (Files) |
| Server | `valve_WON/dlls/hl.dll`, 2001, plain PE (Files) |
| BXT | started by `Injector.exe` from the batch file (Files) |

`valve/cl_dlls/client.dll` is encrypted. The WON one is not, so start with WON.
The current Steam version has its own leaderboard category and can follow.

## Leaderboard rules that shape the design

- Runs must use the **latest version of BXT** (Rules). A BXT fork would fail
  this. The local fork in `../BunnymodXT` also carries backwards mode.
- Commands must be on a whitelist. `map c1a0`, `bxt_timer_reset` and
  `bxt_timer_start` are allowed only in the run-start bind (Rules).
- Timing starts after loading `c1a0` and ends on the final hit on Nihilanth.
  The default leaderboard time excludes loads (Rules).
- Demos are required for every run (Rules).
- Neither the rules nor the whitelist mention a second injected DLL or live
  ghosts. **Ask the moderators before anyone submits a run made with it.**
  Private races do not depend on the answer.

## Working beside BXT

BXT finds engine functions by byte pattern and detours them. A second DLL that
patches the same functions first can break that search. So:

1. Install as `GhostRunHL.asi`. `voice_miles.dll` starts the Miles sound library,
   which loads every `.asi` file beside `hl.exe` (Live). No injector is needed.
2. Read the engine function table that `Initialize` copies into `client.dll`.
   In this build it is at `0x27067078`, 151 pointers (Files). This avoids
   patterns in the encrypted `hw.dll`.
3. Hook `HUD_CreateEntities`. It runs when the scene is built, is exported by
   the WON client (Files) and is not hooked by BXT (BXT). Its first instruction
   is a call, so redirecting it changes only four bytes.
4. For the HUD, redirect the call inside `HUD_Redraw`, 15 bytes in. BXT detours
   only the start of that function, and both HUDs draw (Live).

With and without GhostRun, BXT logged the same functions as found, missing and
hooked (Live).

Useful table entries (SDK): `GetLocalPlayer`, `pfnGetLevelName`,
`GetClientTime`, `pfnClientCmd`, `CL_CreateVisibleEntity`, `pTriAPI`.

BXT offers no usable API for its timer. Its BunnySplit pipe accepts one client,
which LiveSplit normally occupies (BXT). GhostRun sums
frame times outside loads instead, which stayed within 0.2 seconds of BXT over
25 seconds with a level change and a pause (Live). BXT's timer does not rewind on a
quickload (BXT), so it is a sound race clock. A small upstream export for the
timer would be cleaner; ask the BXT maintainers.

## Drawing the ghost

Submit a client-only entity from `HUD_CreateEntities` with
`CL_CreateVisibleEntity`. Never create a server entity: it could enter saves,
collide, be targeted or change the game's behaviour.

- `models/player.mdl` is already precached in single-player (SDK) and draws
  translucent in the right place (Live).
- Submit it as `ET_NORMAL`. The player path rejects any index above
  `maxclients`, which is 1 here (SDK).
- That path does not blend legs and torso or attach the held weapon (SDK).
  Recordings keep the leg animation while moving and the stance otherwise (Live).
- Do not call the engine's random functions from ghost code.
- First fallback: a translucent box drawn with `pTriAPI`, as BXT does for triggers.

## Maps

The campaign has 96 maps, `c0a0` to `c5a1`, with 222 distinct exits (Files).

- **Identity**: use a map index plus a hash of the map file, so modified maps
  do not show misplaced ghosts.
- **Neighbouring maps**: each has its own coordinates, but 219 of 222 exits
  have a landmark in both maps (Files). The difference between the two landmark
  positions converts coordinates, so a ghost just across a level change can be
  drawn in place. Do this for direct neighbours only: 15 checks around loops
  disagree by more than one unit, so there is no single world grid.
- **Progress**: maps are revisited and can be skipped by save warps. Score the
  furthest route point reached, with a first-arrival time for each. Loading an
  older save must not remove progress. Allow missing splits.

## Saves and loads

| Event | Ghost seen by others |
| --- | --- |
| Quicksave | No change |
| Load on the same map | Jump to the new position, no interpolation |
| Load on another map | Leave this map, appear on the other |
| Level change | Same as above, and record a split if it is new progress |
| Long load or pause | Hold the last pose, show `loading` or `paused` |

Each sender increases `epoch` on every detected load or level change.
Receivers never interpolate between epochs and drop poses from older ones.
Detect loads from a changed level name or a jump in client time. A quicksave
followed at once by a quickload may be missed, which is harmless because the
position barely changes. A same-map load, a level change and a load back to the
earlier map were each detected exactly once (Live).

Telling a level change from `map` or `changelevel` (Live): all restart the clock at
about 1, so the clock does not help. A level change keeps the player's place
relative to the shared landmark, while the others put them exactly on the first
`info_player_start`. Of the campaign's 205 touch triggers, 203 fired in a test and
only the one into `c5a1`, after the end, was mistaken for a typed map. A loaded
save continues within 0.1 seconds of its clock. The first frame on a new map can
show the player at 0,0,0. Dying can restart the map last loaded with `map`.

Networking needs its own thread. SA polls on the game thread and treats a peer
as gone after 2 seconds (Repo). A blocking load would look like a disconnect.

## Server

### Why the current protocol does not fit

Guests send to the host, and the host re-encrypts and forwards to every other
guest through the relay. Snapshots are always 1,356 bytes, mostly GTA bones (Repo).

With 8 players at 20 Hz the host sends 140 own and 840 forwarded packets per
second. At 1,468 bytes each that is **11.5 Mbit/s of upload from one player's
PC**, and 980 packets/s against the relay's limit of 1,000. If the host's game
stalls during a load, everyone's ghosts stall. In Half-Life that is constant.

### What was built

`Topics` in `relay.py`, `core/network/Topics.h` and `Live.h`. It follows the model
below, with these differences:

- There is no host at all. Everyone with the room code is equal.
- The relay keeps the last value per player and stream, not per topic, so a runner
  who changes map leaves nothing behind on the old one.
- Topic rooms have their own packets on the same port. Relay version 1 is unchanged.
- A new address must return a cookie before the relay sends it anything large, so
  a forged address cannot aim a room's traffic at someone else.
- Ready and GO work without a host. The relay sends its clock with every
  subscription reply. The ready runner with the lowest ID announces when all games
  load the start. Each one pauses there with `setpause` and says so. When all have
  loaded, the lowest ID announces the real start, 5 seconds ahead.
- The pause must wait about 0.1 s after the player appears on the map. The first frames
  can come before the game has finished connecting, and a pause then leaves a black
  screen (Live).
- Everyone repeats its own result of the last race, so the table survives lost packets
  and runners who start something else.
- A room can be listed as a public lobby. The entry holds the room's secret, sealed
  with a key made from the password if there is one. Only the client that listed a
  room can change its entry, and it goes away with the last runner.
- The segment is one more message that every member repeats, so it outlives its owner.
  It names the save and its hash.
- Not built yet: neighbouring maps, spectators, map hashes.

Eight simulated runners passed over UDP, TCP and the fallback, with loads, a frozen
game and a relay restart. On loopback, a level change showed after about 60 ms.

### Proposed model

The relay fans out directly. The host only controls the race setup and GO.

| Topic | Content | Delivery |
| --- | --- | --- |
| `room/control` | route, ready, GO, finish | repeated until acknowledged |
| `room/presence` | map, epoch, progress, time, state | on change and 1 Hz, last value kept |
| `room/pose/<map>` | position, angles, velocity, animation | 20 Hz, newest wins, may be lost |

- A client subscribes to `control`, `presence`, its map and direct neighbours.
  A spectator can subscribe to any map.
- The relay keeps the **last value** per player and sends it on subscribe, so
  ghosts appear right after a load instead of on the next update.
- `presence` drives the leaderboard and "Anna: c2a5, +0:12" for runners on
  distant maps.
- Topics are random-looking IDs derived from the room key and map name. Payloads
  stay encrypted under a room key, so the relay still learns no game data. Room
  codes already let every holder derive all seat keys (Repo), so this gives up
  little. The relay checks the sender's seat token.
- Send poses over UDP, with the existing TCP fallback. A general broker adds a
  service and queues stale positions when a connection stalls.

### Cost

Estimates with a 40-byte pose and 44 bytes of header and encryption per ghost,
at 20 Hz, with everyone on the same map (the worst case):

| Players | Upload per player | Download per player | Relay output |
| --- | --- | --- | --- |
| 8 | 24 kbit/s | 100 kbit/s | 0.8 Mbit/s |
| 32 | 24 kbit/s | 430 kbit/s | 14 Mbit/s |

At 8 players the big saving comes from smaller packets and removing the host
from the path. Map filtering is a bonus there and matters for larger rooms.
Python should handle 8-player rooms; load-test before allowing 32.

### Prior art

Portal 2's [GhostServer](https://github.com/p2sr/GhostServer) (MIT) solves a
close variant. TCP carries map changes and events. Every 50 ms it sends all
players' poses to all players, and the client hides ghosts on other maps. It
filters only taunts, locators and voice by map. That supports the split between
events and poses, and shows that map filtering is optional in small rooms.
Two web searches found no live ghost tool for GoldSrc.

## Race flow

1. The host picks full game or a chapter and difficulty. The relay shares it.
2. Everyone readies up. Clients compare game build and map hashes.
3. At GO each client runs the player's normal start sequence: set `skill`,
   `map c1a0`, reset and start the BXT timer, start `bxt_autorecord`.
4. GhostRun shows live gaps by elapsed race time and by load-free time.
5. Finish: `Server::nihilanthDying` reads his `deadflag` through the server's own
   function table. `DyingThink` sets it on its first call, where BXT stops (SDK, BXT).

Chapter races can use the community's published configs and saves. GhostRun
must never read, write or synchronize a runner's own quicksaves.

## Reuse from GhostRun

| Keep | Replace |
| --- | --- |
| Room codes, invites, encryption, relay sockets | Host forwarding, fixed 1,356-byte state |
| Names, lobby readiness, countdown | SA save and pack transfer |
| `Timeline` recording idea | Its 30-minute limit and 200 ms gap rule |
| `Hud` rectangle drawing | GTA menus and bone poses |

`Race` accepts 128 steps in a fixed order, so skipped maps need new progress
code. Keep relay version 1 working for SA and VC, and add this as version 2 on
the same port.

## Suggested order

1. **Coexistence test** (done): run beside BXT and log map, position and client
   time across level changes and loads.
2. **Ghost test** (done): draw `player.mdl` at a fixed point, then save, load,
   record a demo and play it back.
3. **Local ghosts** (done): record and replay a run across maps with epochs.
4. **Relay version 2** (done): topics, last values and simulated clients that load,
   stall and change maps. This needs no game and can run in parallel.
5. **Two-player race**: presence, live ghosts, GO, splits and finish.
6. **Neighbouring maps, spectators and larger rooms.**
7. **Demo import**: turn leaderboard demos into ghosts. The
   [hldemo parser](https://github.com/YaLTeR/hldemo-rs) is a starting point.

Steps 1 and 2 tested whether the client design holds, and it did. Not covered yet:
a full run, save warps, changing the resolution in game and the Steam client.

## Open questions

- Will moderators allow a second DLL and live ghosts in submitted runs?
- How long do loads block the main thread, especially on slower PCs?
- Which category first: WON scripted, scriptless or with save warps?

## Sources

- [BunnymodXT](https://github.com/YaLTeR/BunnymodXT)
- [Half-Life SDK](https://github.com/valvesoftware/halflife)
- [Leaderboard and rules](https://www.speedrun.com/hl1),
  [command whitelist](https://goo.gl/t8b3hh)
- [GhostServer](https://github.com/p2sr/GhostServer),
  [SourceAutoRecord](https://github.com/p2sr/SourceAutoRecord)
