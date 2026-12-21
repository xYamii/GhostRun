# Integrating a game

GhostRun uses C++17 headers and small game-specific types. The host plugin
owns the game loop, thread boundaries, engine calls and input. It supplies
observations to the core and applies the resulting actions. A game's code
can include the core. The core cannot depend on a game's headers.

Start with [the map race fixture](../tests/CoreTests.cpp) and compare it with
[the SA network adapter](../games/gta-sa/Lan.h). The fixture uses a numeric
map ID, a two-step route, a 2 KiB save and a one-dimensional pose.

## Race loop

1. **Observe** game state in the adapter. Use a monotonic millisecond clock.
   Feed checkpoint events to [Race](racing/Race.h). A failed attempt keeps
   the current step. Provide a route with a split count and explicit manual
   finish rules for [Standings](racing/Standings.h).
2. **Connect** with [RoomFiles](network/Rooms.h) and
   [RoomSession](network/Session.h). Poll on the game thread. ConfigJob can
   read room settings and resolve a relay address in the background. Close
   the session on disconnect.
3. **Synchronize** the level and selected files. The game adapter defines
   what a valid plan is and how to identify it across machines. Call
   [RaceLobby::update](lobby/Lobby.h) with the latest tracks, presence,
   readiness input and eligibility each tick. Continue ticking when the
   title or pause menu replaces the gameplay loop. Only the host commits GO.
4. **Start** after the game verifies its load. [GridHold and CountdownGate](lobby/Start.h)
   handle the stable frame, watchdog and single application of the approved
   settings. Supply the game's selection, validation and apply callbacks.
5. **Render** a [Timeline](replay/Timeline.h) using the game's sample and
   space identifiers. The motion policy controls optional secondary targets
   and interpolation. Keep process pointers and local rendering handles
   out of network snapshots. GTA integrations may reuse
   [vehicle motion](../games/gta-common/Replay.h).
6. **Report** progress in the snapshot. Build a fresh board for each frame
   and keep the split log and results feed for the race. [updateBoard](lobby/Leaderboard.h)
   compares the participants at the same split. [SharedHud](ui/Hud.h) draws
   through a rectangle callback. The adapter can also drive native menus.

## Compatibility boundaries

- [RoomSession](network/Session.h) uses an authenticated protocol byte,
  eight seats and a fixed 1,356-byte snapshot inside a 1,400-byte datagram.
  SA uses protocol 25 and previously used 24. Assign a distinct byte to a new incompatible game
  before connecting clients. Zero unused bytes and validate the sender,
  plan, pose and progress before use. The relay forwards opaque traffic.
- [Bundle](packs/Publication.h) tracks revisions, chunk assembly and hash
  checks. The adapter supplies the block format, reference decoder, native
  replay rules and installation paths. The legacy block transfer assumes a
  multiple of 1 KiB and fewer than 256 chunks.
- [GRPACK1](packs/Pack.h) assumes a fixed save size per format. It has no
  game identifier. Keep the SA catalogue and slot handling in the SA adapter.
  Use an explicitly versioned format before distributing packs for another
  game. Never infer game compatibility from the file extension alone.
- Windows sockets, file APIs, BCrypt and GDI remain platform dependencies.
  Game addresses, Direct3D calls, model tables and mission IDs stay outside
  the core.

Run `python tests/run.py --core` from the repository root after changing any
shared contract. Run the full suite to check SA compatibility.
