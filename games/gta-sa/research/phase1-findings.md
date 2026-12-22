# Phase 1 handoff — San Andreas race tournaments

| Field question | Finding on 2026-12-22 |
|---|---|
| 1. Markers | [Four marker centres](#markers) are recoverable from the saves, but the tournament gate is off in every save checked. |
| 2. Course menu | [G352 tracks the highlight](#entry-and-menu), L49 moves from 1 to 2 on acceptance and L53 becomes 1 on cancellation. |
| 3. Threads | [TRACE dispatches mission 35](#entry-and-menu), which names itself CPRACE, but actual thread timing is unmeasured. |
| 4. Countdown and GO | [L49 moves through 7–10](#countdown-and-hold), control is enabled during 10 and state 11 follows setup of the clock. |
| 5. Progress | [L442 indexes the player](#progress-and-place) in the checkpoint and lap arrays, and Little Loop appears to have one lap. |
| 6. Finish | [L49 entering 13](#finish-and-failures) is the strongest candidate for a player finish independent of place or previous wins, pending live confirmation. |
| 7. Place | [L450 is computed from L229 + 1](#progress-and-place) for road races, separately from the crossing test. |
| 8. Cleanup | [State 14](#results-and-cleanup) has an approximately eight-second scripted results deadline before normal cleanup. |
| 9. Hold | [State 10 before control release](#countdown-and-hold) is worth testing against the native timer, but an Esc freeze and precise release have not been demonstrated. |

**Status — static evidence only. No live scenarios completed.** The next
agent needs an unlocked save and interactive gameplay. The user asked to
continue with available files and document the gap. No saves, game files,
GhostRun code or trace code were changed. No game memory was written.
There are no live timestamps, measured polling windows or raw TSVs yet.
Keep the tournament feature gated until the live checks pass.

## Live run 1 — Whirly Bird Waypoint (23), finished

[logs/air-1.tsv](logs/air-1.tsv), 2026-12-22. The save was V1 checkpoint
72 with G1398 set by `tools/satrace/unlock_races.py`, loaded from slot 5,
entered at the LV Airport marker on foot. The trace sampled about every
16 ms. Times below are `gta_ms` (CTimer, which tracked the race timer
to one frame, so `0xB7CB84` is confirmed).

| Moment | gta_ms | Observation |
|---|---:|---|
| Marker entered | 10606650 | `cprace*` starts (mission thread), G409 0→1, L49 = 1. TRACE runs as non-mission `trace`. |
| Menu | 10606667–10611523 | G352 cycles 19–24 as the highlight moves. Accepted on 23. |
| Accept | 10611523 | L49 = 2, 500 ms fade out, then L49 4 → 5 (3 and 6 never sampled). |
| Countdown | 10612076 | L49 = 7 for one frame, then 8 → 9 → 10 at 10612094, 10613106, 10614114. G6960 = G16 + ~999 at each step. |
| GO | 10615124 | L49 10 → **12** (solo air race skips 11). L206 = 10615123 (game time at GO, set once). L253 = 1, L257 = 1. G6960 restarts at 16 and counts race ms. |
| Final crossing | 10813012 | L49 12 → **13**, L257 26 → 27, L273 0 → 1, L36 = 1. Next frame L451 = 197 (s), L253 = 0. |
| Results | 10813206 | L49 = **14** about 194 ms after 13. `cashwin` starts, PASSKEY RACE23, G2323 0 → 1, L452/L453 = 3:17. |
| Cleanup | 10823005 | About 9.8 s later CPRACE ends and restarts at L49 = 1 (the course menu reopens), then ends when backed out. G409 → 0. |

- **Finish signal holds for this run.** L49 reaches 13 exactly once, at the
  final crossing, and stays readable for about 190 ms, far longer than
  the 25 ms poll.
- **Native race time.** CTimer at 13 minus L206 = 197,889 ms. The solo
  timer read 197,904 ms (one frame later). GhostRun now scores legs this
  way, so countdown left after a shared GO no longer affects times.
- **G121, G2209 and G352 keep their last values after a race** (all
  already set when the log started). Only CPRACE running with L49
  identifies an attempt.

## Live runs 2 and 3 — failures and Esc

- [logs/air-2fail.tsv](logs/air-2fail.tsv): the player died while racing.
  L49 stayed 12 from GO (10837381) until CPRACE ended at 10849112, with
  no 13 or 14. The detector counts a failure and no finish.
- [logs/air-3-esc.tsv](logs/air-3-esc.tsv): Esc pressed during the countdown,
  then the plane was destroyed. Each countdown step (8 → 9 → 10 → 12)
  still took exactly 1007 ms of game time, while 3–4 s of wall time
  passed. **The countdown runs on game time and freezes while paused.**
  After the crash L49 went to 0 and CPRACE ended, with no 13 or 14.
- Both runs started with G2323 = 1 (course already won), so a repeat
  attempt behaves the same up to GO.

- **Still to confirm live:** a repeat win and a lower place reaching 13,
  and a road race with AI (state 11, place L450, lap total L224). Also
  GhostRun's own hold (code pause) on the countdown.



The [field brief](../PHASE1_FIELD_BRIEF.md) applies. The dev install at
`C:\Users\jeff\Documents\gta` has the expected 14,383,616-byte executable
and GhostRunSA.asi. The SHA-256 of `data\script\main.scm` matched
`601DEF3BAAE766CE6A23E2F0B9B48F6B33C9A64E2FC32EB4F22DDEA8B868B0FA`.
All numbers below are decimal. **Offsets are zero-based file positions in
that script**, never process addresses or timestamps. G and L denote SCM
global and mission-local indices. Mission 35 occupies bytes
`[1042174, 1094428)` per the mission table. Opcode names were cross-checked
against the [Sanny Builder SA command definitions](https://raw.githubusercontent.com/sannybuilder/library/master/sa/sa.json).

| Save checked offline | G86 driving school | G1398 marker gate | G2301 Little Loop won |
|---|---:|---:|---:|
| Slot 3, Ran Fa Li | 0 | 0 | 0 |
| Slot 4, Big Smoke | 0 | 0 | 0 |
| Slot 8, Big Smoke, matches V1 checkpoint 2 | 0 | 0 | 0 |
| All 131 entries in build/V1.grpack | 0 | 0 | 0 |

Slots 3 and 4 were the only occupied personal slots 1–7. In these save
layouts the second BLOCK starts at byte 317, the script block length is
43,808 and global `n` is a little-endian word at `326 + 4*n` (four bytes).
All 131 packed save hashes matched [Checkpoints.inc](../Checkpoints.inc).
No save was loaded. The four venues are **predicted locked** from their
common gate, without a visual marker check.

The code at 183994–184108 checks G86 = 1, G593 > 3 and G1398 = 0,
then passes through additional checks including G1414 before setting
G1398 = 1. [Segment.h](../Segment.h) identifies G86 as driving school.
[Story.h](../Story.h) links G593 = 4 to Verdant Meadows. V1 checkpoints
71–109 satisfy the G593 test but none has passed driving school. If using
V1, a candidate is checkpoint 72 (G593 = 5). Complete driving school through
normal gameplay, allow the unlock sequence to run and check all four markers.
This is an untested route to a suitable save. Back up the entire user-files
directory before any slot change. Preserve personal slots and the current
slot 8. Prefer a ready unlocked save with Little Loop still unwon.

## Markers

All 131 V1 entries agree on the following values to three decimals.
The marker checks read G562–565 for X, G566–569 for Y and G570–573 for Z.
These are script centres. Capture the player's actual entry POSE separately.

| Venue | G2209 | G352 range | X | Y | Z | Launch offset |
|---|---:|---|---:|---:|---:|---:|
| Los Santos | 0 | 0–8 | 1766.134 | -1704.228 | 12.473 | 70367 |
| San Fierro | 1 | 9–14 | -1922.922 | 282.715 | 40.039 | 70457 |
| Las Venturas | 2 | 15–18 | 1636.916 | 912.948 | 9.689 | 70547 |
| LV Airport | 3 | 19–24 | 1701.690 | 1649.193 | 9.630 | 70637 |

At 69836–69884 and 70235–70323, TRACE checks player availability,
G409 = 0, ability to start a mission, G1398 = 1 and on-foot proximity
(opcode 00FF, radii 1.2, 1.2, 2.0). Wanted-level and time-of-day
effects remain untested. Do not infer eligibility from G352 alone.

## Entry and menu

- At 70323–70640 the selected branch sets G409, disables control, sets
  G121 = 1 and G2209 to the group, then dispatches mission 35 via 0417.
  At 1042286–1042493 CPRACE initializes tournament state L49 = 1,
  L53 = 0 and venue bounds L50/L51. Confirm the group and course every
  attempt because other callers use this mission too.
- At 1042493–1042545 and 1048069–1048329 the menu bounds and cycles G352.
  A previous selection may already be correct. Require the current value,
  without requiring a change event. At 1048330–1048494 pad button 15
  takes the L53 = 1 return path. Button 16 starts a 500 ms fade and
  sets L49 = 2. L242/L243 participate in button debouncing. Verify actual
  PC bindings and setup duration in game. The fade argument alone cannot
  tell us the time to grid.
- Setup advances L49 through 3, 4, 5 and 6 at 1049737, 1049900,
  1050820 and 1050932. Check for these transitions before accepting a
  countdown. A menu visit followed by Back must never arm the grid.

## Countdown and hold

At 1044808 the mission loop waits a tick, then samples game time into G16.
At 1053347–1054517 the script disables control and enters L49 = 7.
The countdown text keys RACES_4, RACES_5 and RACES_6 precede states
8, 9 and 10. Each sets G6960 to G16 + 999. The final time comparison
at 1053645 precedes RACES_7 and `SET_PLAYER_CONTROL(true)` at 1053696.
The script initializes G6960 and L206 from G16 at 1054450, handles the
solo timer separately and sets L49 = 11 at 1054511.

**Hold experiment.** During state 10 pause with Esc, check that game time,
countdown, opponents and player stay still, resume and mark the first
controllable frame. State 10 spans roughly the last second. Freezing at its
entry could leave nearly a second of native countdown after shared GO.
Measure this before choosing a hold point. State 11 comes after the
control-enable instruction. State 12 is later still, after a checkpoint
test at 1057896–1057916. Neither is a proven pre-GO hold.

The [timer reference](https://raw.githubusercontent.com/DK22Pac/plugin-sdk/master/plugin_sa/game_sa/CTimer.cpp)
agrees with the tracer's `0xB7CB84`. Its advance and pause behaviour on
this install are still unverified. The current trace does not record G16,
G6960, opponent poses or the exact control-enable frame.

## Progress and place

| Field | Candidate | Static evidence |
|---|---|---|
| Player index | i = L442 | 1052933–1052952 assigns the player handle into L395 + i and saves the racer index. Check 0 ≤ i < L256 before indexing. |
| Checkpoints | L257 + i, threshold L250 | 1057983–1058017 increments the racer's counter then compares with the course threshold. |
| Laps | L273 + i, total L224 | 1058084–1058134 updates and tests completed laps. The displayed lap is derived separately at 1060944–1060990. |
| Position | L450 = L229 + 1 | 1061124–1061138 precedes the position display. L229 is recomputed in the race loop. Capture L450 after the loop resolves. |
| Road time | L451 | 1061462–1061499 computes integer seconds from G16 minus G6960 while L49 < 13. Use GhostRun elapsed milliseconds for scoring. |
| Solo air time | G6960 | 1054466–1054510 starts a separate timer for L256 = 1. Verify units and final display live. |

L224 defaults to 1 at 1044703. The other explicit lap totals found were
12 and 6 in the stadium branches for IDs 25 and 26. The following are
course setup constants, **not observed checkpoint crossings**.

| Native ID | Course | L250 | L256 racers | Assignment offset |
|---|---|---:|---:|---:|
| 00 | Lowrider Race | 12 | 6 | 1063604 |
| 01 | Little Loop | 11 | 6 | 1064114 |
| 07 | Badlands A | 31 | 4 | 1069142 |
| 08 | Badlands B | 33 | 4 | 1070256 |
| 09 | Dirtbike Danger | 19 | 6 | 1070950 |
| 15 | SF to LV | 27 | 6 | 1076512 |
| 19 | World War Ace | 35 | 1 | 1080206 |
| 22 | Chopper Checkpoint | 27 | 1 | 1085240 |

## Finish and failures

**Best candidate — the first transition to L49 = 13 for the armed course.**
At 1057983–1058157 the mission advances a checkpoint, tests the lap total
and compares the current racer's character handle with G3 (the player).
Only the player's final-lap path reaches the assignment at 1058303.
The script checks story mode and position afterwards. The award routine
at 1090759 checks first place or a single racer. Little Loop's path at
1091133–1091186 checks G2301 = 0 before recording the first win.
These separate branches support testing a lower placing, repeat win and
air completion as finishes. **None has yet been confirmed live.**

Look for a sequence of the correct CPRACE instance, G121 = 1, expected
G2209 and G352, armed countdown, an active race, then 13 followed by 14.
Latch once for the current attempt. An AI checkpoint, G2301, a PASSKEY,
thread loss or an old results screen alone cannot prove a new finish.
Failure branches around 1055734–1056287 return without the direct state-13
assignment. The L207/L446 path sets a deadline of G16 + 25,400 at
1055658–1055674. Test leaving the vehicle and waiting. Do not assume a
course-wide time limit from that deadline.

## Results and cleanup

The state dispatch at 1044849 sends 13 to 1061755 and 14 to 1062262.
The results path calls the award routine at 1062225, sets G6960 to
G16 + 8,000 and writes L49 = 14 at 1062248. The result loop checks the
deadline near 1062955. Cleanup uses the venue at 1093690–1093892 and
clears G409 at 1094417. Actual reward, control return and thread-end
ordering remain open.

State 13 may last just one script tick. Measure the shortest observed
13 window and the longer 13/14 interval separately. Test whether a 25 ms
observer misses 13. State 14 may corroborate a missed crossing after a
known racing state, but it cannot recover an exact crossing timestamp.
Prefer game-update capture for timing if polling misses the edge.

## Next agent checklist

1. Recheck the script hash and use only the dev install. Follow the
   [brief](../PHASE1_FIELD_BRIEF.md) for all ten scenarios. No need to
   enable GhostRun tournaments to play vanilla races. Verify all four
   flags and the initial G2301 value before the first-win baseline.
2. From the repo root, after loading a suitable save, run the supplied
   [read-only trace](../../../tools/satrace/sa_race_trace.py). Use a fresh
   filename every time because the script opens its output in write mode.

   ```powershell
   New-Item -ItemType Directory -Force games/gta-sa/research/logs
   python tools/satrace/sa_race_trace.py --out games/gta-sa/research/logs/09-menu-back-a.tsv
   ```

3. Start with menu-only cancellation, ideally at the LV road venue to
   cover group 2. Then run Little Loop first win and repeat without
   reloading between them. Reload the original unwon save and repeat
   the pair. Compare lower place, wreck, abort, timeout if available,
   San Fierro, plane, helicopter and a story rematch. Record Esc during
   one countdown and an uninterrupted control run. Type notes into the
   trace console and stop with Ctrl+C after cleanup.
4. Reconstruct L49 and related fields from LOCALS0 plus LOCAL deltas,
   resetting on LOCALS-END. Link each finding to its TSV and wall_ms
   and gta_ms interval. Notes entered by hand can lag. The 4 ms sleep
   is not a guaranteed sample rate, and changes have no per-poll heartbeat.
   The [script structure](https://raw.githubusercontent.com/DK22Pac/plugin-sdk/master/plugin_sa/game_sa/CRunningScript.h)
   shows why the tracer's active + mission filter may omit TRACE. A missing
   THREAD row cannot establish that TRACE stopped. Also check marker POSE
   after leaving a vehicle, since the [game adapter](../Telemetry.h) checks
   the riding flag and the trace follows any non-null vehicle pointer.
5. After live validation, the implementation points are
   [Live.h](../Live.h) for `courseToPrepare()`, `courseArmed(currentLeg())`
   and local retry, and [Missions.h](../Missions.h) for the finish.
   The `activity >= AllTags` shortcut currently skips `observe()` for
   Tournament and the activity branch forces progress to zero. A local
   retry also bypasses the normal launch path. Test these explicitly.
   Leave the existing [RaceListReferee](../RaceList.h) in charge of
   advancing once the fixed roster has finished.
