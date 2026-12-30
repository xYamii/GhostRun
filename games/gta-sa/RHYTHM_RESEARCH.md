# Dance and lowrider feasibility

These are research notes for a future build. Neither challenge is in
0.0.17-alfa. The observations below come from static inspection of the
local GTA SA 1.0 US mission scripts. They still need a live game trace.

## What the game can report

| Mission | Existing start | Candidate finish |
| --- | --- | --- |
| Life's a Beach | V1 008 | The mission accepts the completed dance with at least 2500 points |
| Cesar Vialpando | V1 012 | The lowrider contest ends with the player's score above the rival's |

Both missions can use the regular game controls and installed game data.
The simplest timed route would include the trip from the save and end
before the rest of the mission. A start directly in the minigame would
need separate investigation of mission setup, participants and timing.
A points leaderboard would also need a scoring rule and network support.

## Script observations

Use the mission thread check in `Missions.h` before reading shared script
state. G and L below are indices into globals and mission locals respectively.
Offsets are relative to the indicated mission in the inspected `main.scm`.

- **MUSIC1** (file offset 969727) starts the streamed DANCE script and
  sets L197 to 1. L199 starts at 0. After the dance the mission compares
  G5296 against 2500 at +4408. The pass branch sets L199 to 1 at +4454.
  L198 marks failure. Wait for the pass transition in the same attempt,
  even if the score reaches the threshold earlier.
- **SWEET6** (file offset 609139) waits in L35 phase 7 while LOWGAME
  keeps G1017 at 1. Watch G1017 fall as the mission advances to phase 8.
  Compare player G1018 with opponent G1019. The mission uses a strict
  greater-than comparison at +28430 and sets L36 on success. A tie loses.
  Verify the score remains stable through the fade before choosing the
  exact frame to stop the timer.

## Live checks before implementation

Trace each phase through a win, loss, pause, abort and reload. Verify a
tie in the lowrider contest and a dance that crosses 2500 mid-routine.
Discard any pending attempt on thread changes or loads. Confirm that
stale scores, a visit to a club and a separate lowrider contest cannot
award a finish. Compare host and guest results across a retry.
