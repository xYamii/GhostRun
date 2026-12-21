# GhostRunSA | Main-menu multiplayer lobby | 2026-12-18

This replaces the previous roadmap. Complete the lobby and repeatable race
cycle before unrelated features, menu polish or release work. The reference
below describes the pre-refactor build. The milestones are planned work.

## Player flow

GTA main menu > GhostRun > Create room / Join room > Lobby.
Keep the normal GTA menu usable. Support mouse and keyboard throughout.

- Create opens the host lobby with a repeatable Copy room code button and
  success/error feedback. Join offers Paste, a masked field (****), Join and
  Back. Never echo the code in errors, logs or the roster. Clear on exit.
- Everyone sees the roster, transfer progress, segment summary, replay,
  Ready / Not ready toggle and Leave. Explain why a blocked action is disabled.
- Host edits segments, conditions and loadout, picks a checkpoint or personal
  save and a replay, then clicks Share save and replay. Guests receive the
  published files automatically, including anyone joining later. No fetch
  prompt. Show this behavior before Join.
- Host clicks Start once everyone including the host is ready. Everyone loads
  the same save, waits in place for the last runner, then sees 3, 2, 1, GO.
- Finish locks that runner's time and splits. They can drive around and
  watch others finish. When all finish, return everyone to the same lobby
  in the main menu with results, setup and files retained, readiness cleared.
- Host controls during play include Restart same segments (reload the shared
  save for everyone and repeat the loading wait and countdown automatically)
  and Return to lobby (cancel the run and return everyone without restarting).
  Keep these separate from Leave room.

## Implementation order and exit checks

Progress 2026-12-18. Native title menus committed in 64aab6a. TitleMenu.h handles
the entry, masked join and lobby. Plugin.cpp wraps the title loop only
(0x53E7A5 and 0x53E82D, page 34). GTA draws the fourth entry at (548,384)
in its 640 x 448 coordinate system. Check bottom-right placement, mouse
hover and keyboard selection after Quit. F4 remains available if another
mod owns the slot. The title lobby borrows GTA's native Start Game page
during input and drawing only. Verify Escape from Join and Players, then
check the original Start Game page after leaving GhostRun. The gameplay
F4 menu remains separate. Live::titleFrame polls without a world.
GridTests exercises two clients going from the title lobby to gameplay
at different times. Still verify real loading stalls and return through DxWnd.

Phase 2 preview uses protocol 17 on every PC. State is 1336 bytes and the
datagram is 1380. Presence distinguishes title, loading and world. The
room's existing keys identify the session. Control.revision tracks setup
changes, epoch identifies a race attempt and phase reports host transitions.
The native lobby offers Ready and Unready before segment setup. Manual
loads withdraw the vote. The host still needs all players ready in-world
to start. Loading and Returning currently report local load and race reset
events. Coordinated reload, return and acknowledgments remain in steps 4–5.

Phase 3 uses protocol 19 with 1356-byte state and 1400-byte datagrams.
Share save snapshots the host's current GTA replay.rep each time, plus
an optional GRR1 ghost. F4 personal save sharing includes replay.rep too.
The title lobby and gameplay receive publications automatically. Test the
new screens and replay playback in GTA. Next implement the load barrier and coordinated starts
in step 4, including verification through DxWnd before enabling auto-load.

### 1. Prove the GTA lifecycle first

In Plugin.cpp trace front-end drawing, input and network ticks before a
world exists, during loading and on shutdown of a world. Current mouse
handling explicitly skips the front end. Prototype a clickable GhostRun
entry and a minimal lobby with Back. Keep session ownership outside world
objects. Release world pointers and input hooks safely on transitions.

On the target build test title > slot 8 > reload > title > slot 8 with two
connected clients. Verify actual save identity, playable player and stable
world before reporting loaded. Check whether loading stalls networking and
allow for it without accepting stale ready packets. Test holding movement,
mission progress and race clocks until GO. Record what can safely be paused.
If automatic load is unsafe, guide manual slot 8 loading and keep the same
loaded checks. If title return fails, use an in-game lobby as an interim
fallback and keep native return open. No automatic start on an unknown save.

### 2. Build the lobby and session model

Reuse Invite.h, Lan.h, Menu.h and Hud.h. Separate lobby commands from F4
and gameplay hotkeys. Route all controls through the same permission checks.
Use host-owned phases Lobby > Loading > Countdown > Racing > Returning >
Lobby. Track room, published setup revision and run ID separately. Reject
stale transitions and duplicate commands. Bump protocol from 16 and test
mixed versions. Preserve the relay's 1400-byte ceiling (1372 already used)
with separate control and transfer messages. Verify relay compatibility.

### 3. Publish and synchronize files

Extend existing save sharing and Replay.h validation. Publish an immutable
snapshot with settings, split order, file types, versions, lengths and hashes.
Serve the latest revision on join/reconnect and retry missing chunks with
bounded bandwidth. Keep room updates responsive. Invalidate readiness on
edits, block Start until republished and discard superseded transfers.

Bound file sizes and parse counts before allocation. Stage under local names,
verify contents and compatibility before activation, protect existing slot 8
with a recoverable backup and preserve slots 1-7 and personal replays. Never
use a transmitted path. A partial, corrupt or failed transfer stays unready
with a visible retry reason. Acknowledge only the complete matching revision.
Proposed default is one optional reference replay, synced to GO. A save-only
publication clears the previous shared replay.

### 4. Synchronize start and restart

Extend Start.h and Race.h. Require fresh matching acknowledgments and ready
votes from every connected runner. Freeze the roster at Start. Each run gets
a new ID, including retries. Clear timers, splits, results and replay position.
Reload even on the host. Require fresh Loaded reports for this run from all
runners before using the existing acknowledged countdown and host GO.
On failure, timeout, unready or departure before GO cancel to lobby and
release holds. Show who is still loading. Never proceed with a smaller group
silently. Restart bypasses a second ready vote only for the unchanged roster
and verified setup. Otherwise return to lobby.

### 5. Finish and return

Use Results.h to retain final standings across world teardown. Make return
and restart idempotent and repeat host decisions until acknowledged.
Proposed defaults for edge cases follow.

- Mid-run arrivals automatically fetch the latest files and watch until the
  next lobby. Defer slot activation while a world is using it.
- Preserve finished results on disconnect. Count departed unfinished runners
  as DNF after reconnect grace so they cannot block return. Exclude watchers.
- Host loss releases holds and returns guests to GhostRun with an explanation.

## Completion criteria

- Automate phase and permission tests, masked input, late join, republish,
  replay replacement, malformed files, interrupted writes, stale packets,
  missed GO, slow load, disconnects, duplicate resets and final finish races.
- Run existing C++ suites, relay tests and packaging tests. Exercise LAN and
  relayed UDP/TCP with two clients and test roster limits up to eight.
- In GTA verify both join orders, copy/paste, one delayed loader, synchronized
  replay, free driving after finish, automatic return and both host resets
  twice without recreating the room. Check save recovery and normal GTA input.
- Update README, controls, protocol and distribution notes to match tested
  behavior. Document any remaining manual loading or return limitations.

## Later feature | Host moderation

After the lobby and race refactor, add host-only actions to the Players page.

- Kick disconnects a guest immediately. They can rejoin with a valid code.
- Ban disconnects a guest and blocks rejoining this room until the host
  unbans them or closes the room. Enforce bans at admission. Resolve how
  to identify returning guests even if they change names or seats.
- If a code leaks, let the host replace it and invalidate the old code
  while keeping the remaining players connected.
- Test unauthorized guest actions, reconnects and roster changes during
  loading, countdown and racing.

## Project constraints and historical baseline
Work in C:\Users\jeff\git\ghostrunsa. Jeff handles pushes; commit only when
asked and never commit PLAN.md. Keep this a separate Win32 ASI alongside
SilentPatchSA. Target only Jeff's tested US GTA SA executable through DxWnd
in C:\Users\jeff\Documents\gta. Traffic, NPCs and mission simulation stay
local; up to eight runners see collisionless ghosts.

### Pre-refactor build notes

Protocol 16, local changes on f23908a. Every PC in a room needs the same
protocol. The wire format is unchanged. Finishes persist after disconnect,
the menu accounts for short screens and reports preparation and copy errors.
Installed ASI SHA-256 is 45E39315C3A1BC26E4B3FD25AE5A69A6837BD2DD22401BB0D36A087577CDB130.
Previous build is GhostRunSA.asi.p16-CD63FB5E.bak (f23908a).
Older backups include GhostRunSA.asi.mouse.bak (CB184FE9), menu.bak (541DB7DD, c80171f),
p15.bak (C0EAC351), p14.bak.
Full release ZIP is dist\GhostRunSA-p16-45E39315.zip.
The matching -no-pack.zip omits the V1 checkpoints. Only distribute the
intended ZIP, never the entire dist folder. VPS: dist\ghostrun-relay-vps.zip
(relay at srv33.mikr.us:20120, UDP and TCP answer). The running relay works
with protocols 13-16 (blind forwarder, 1400-byte limit).

Controls since c80171f: F4 opens one menu (Room / Race / Ghost / View),
arrows + Enter + Backspace, Shift = x10, held arrows repeat; F9 ready and
F10 start are the only hotkeys. Movement is blocked while the menu is
open. Old keys (F5-F8, F11, Ctrl/Shift combos) are gone.
Wire sizes: Segment 158, State 1328, Datagram 1372 (relay accepts 1400).

## Reference: what is built

Rooms and network (Lan.h, Invite.h, relay.py)
- Room codes GR2-...: F4 > Create new room makes a room from
  GhostRunSA.ini [Host] Relay= or Address=/Port=, writes GhostRunLAN.ini
  and GhostRunRoomCode.txt, copies the code and hosts; Join copied room
  code imports a code (refusing the host's own) and connects. Keys SHA256("ghostrun key"|i|secret);
  every code holder can take any guest seat, the host relay token stays
  private. LAN address autodetect prefers the adapter with a gateway.
- Relay: blind forwarder, UDP and TCP on one port (2-byte frames), dual
  stack. Room ID commits to the host token; guests present a token digest.
  Seats rebind only after 5 s of silence (copied-packet hijack fix).
  Limits: 1000 pps per seat, 3000 pps per IP, 8 rooms per IP (oldest
  evicted), 20 invalid packets/s per IP. Client falls back to TCP after
  3 s of UDP silence (RelayTransport=auto|udp|tcp).
- Packets are AES-GCM with the header as AAD, 10 s freshness window plus
  a per-runner stamp floor across reconnects. Genuine packets outside
  the window show "CLOCKS DIFFER BY N S: SYNC WINDOWS TIME" on both sides.
- Names: [Player] Name= (1-12 ASCII, no parentheses), duplicates Name(2).
- Direct LAN mode only on a trusted LAN; never port-forward it.

Splits (Story.h, Missions.h, Segment.h)
- 89 route steps. Script steps pass on their 0318 key after an observed
  attempt; King in Exile on $2163. Event steps (Busted ped+0x530 == 63,
  Counter $545 1 -> 2, Starts GROVE2/MANSON5) are active from the previous
  split and never fail. 46 is an alternate of 47.
- Dupes: each step also passes when its strand counter (autosplitter
  table, Story.h strands, $87 for Learning to Fly) reaches its value
  after the race's first observation; chains pass at once. Checked
  against all V1 pack saves; Wu Zi Mu/Farewell excluded.
- Races and schools goal: 1 = any tournament win (pass key), 2+i =
  raceEvents[i] ($RACES_WON $2300+i, Kickstart $90, Blood Bowl $1941,
  schools $86/$2201/$1969/$87), first win or pass only.
- Activities: TAXIODD stat 150, TRUCK stat 161, COPCAR local 51,
  FIRETRU $8213, BCOUR locals 760-762. F4 > Finish now (manual finish).
- Time and weather are never changed (speedrunners: the save sets them).
  Conditions keeps four retired bytes that must be zero.

Ghosts and HUD
- Remote cars stream their model (CStreaming::RequestModel 0x4087E0) and
  read the template clump; disabled if limit adjusters patched the code.
  Draw range 300 m. Radar arrows via CRadar::DrawBlips hooks at 0x58AA2D
  (jmp) and 0x575B44 (call). Mesh cache 128.
- Save sharing is opt-in. The host chooses "Share my save" in Segment
  setup. Guests choose "Download host's save" once, then load slot 8.
- Menu mouse: call at 0x541DD7 (UpdatePads -> CPad::UpdateMouse 0x53F3C0)
  wrapped; while the menu is open New mouse state (0xB73418: 7 buttons,
  Z/X/Y floats at +8) is taken for the pointer and zeroed; skipped when
  FrontEndMenuManager is active (0xBA67A4). Invert flags 0xBA6744/45.
  Windows cursor position wins when it moves. Hotspots recorded by Hud.
- UI: Menu.h (MainMenu, commands, MenuContext), Results.h (FinishFeed:
  banner, toasts, final table per clock epoch), Hud.h draws all pages.

## Build and verification notes

Use VS x86 Native Tools from the repo root. catalogue.py reads 2025/V1
(108 Main checkpoints, 23 Satchel variants and five F3 replays).
Run tests from build with V1.grpack present.

~~~bat
python catalogue.py
msbuild GhostRunSA.vcxproj /t:Rebuild /p:Configuration=Release /p:Platform=Win32
if not exist build\V1.grpack python catalogue.py --pack build\V1.grpack
cd build
cl /nologo /std:c++17 /EHsc /W4 /utf-8 ..\Tests.cpp && Tests.exe
cl /nologo /std:c++17 /EHsc /W4 /utf-8 ..\HudTests.cpp && HudTests.exe
cl /nologo /std:c++17 /EHsc /W4 /utf-8 ..\GridTests.cpp /link /BASE:0x400000 /DYNAMICBASE:NO user32.lib && GridTests.exe
cl /nologo /std:c++17 /EHsc /W4 /utf-8 ..\RelayTests.cpp
cd ..
python test_relay.py && python relay_e2e.py
python test_package.py
~~~

Release build, catalogue, C++ tests, UDP and TCP loopback relay tests,
and package tests passed on build 45E39315. Package tests use temporary
folders and a placeholder game executable. Close GTA before running them.
Close GTA before replacing the plugin. Verify executable and ASI hashes,
back up the installed ASI first, and verify the installed copy afterward.
Keep personal saves, DxWnd and SilentPatch untouched. Package with
python package.py (dist\ is gitignored; GTASAsf3.b there is personal).
