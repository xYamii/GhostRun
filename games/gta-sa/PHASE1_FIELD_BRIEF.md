# Phase 1 field brief: race tournaments in the running game

This brief is for an agent that can run and play GTA San Andreas on this PC.
Phases 2–4 of [RACE_TOURNAMENTS.md](RACE_TOURNAMENTS.md) are already in
code. The missing piece needs evidence from the running game. It must show
how a tournament course is entered, held before GO and finished. Collect
that evidence and write it up. **Don't change GhostRun code.** Another agent
implements the adapter from your report.

## Ground rules

- Use the dev install `C:\Users\jeff\Documents\gta`. It is 1.0 US
  (`gta_sa.exe` is 14,383,616 bytes) and already has `GhostRunSA.asi`.
  Leave `C:\gta` and `C:\gta10` untouched.
- `data\script\main.scm` must hash to SHA-256
  `601DEF3BAAE766CE6A23E2F0B9B48F6B33C9A64E2FC32EB4F22DDEA8B868B0FA`.
  Stop and report if it doesn't. Every index below is for that script.
- Stay read-only. Don't edit game files, write game memory or use cheats.
  Don't run trainers or memory editors that write. Use only the trace
  script below to observe.
- Back up `Documents\GTA San Andreas User Files` before changing any slot.
  Keep the user's own slots intact.
- Never commit game files, textures, saves or screenshots of copyrighted
  art to the repo. Logs and your own notes are fine.

## Setup

1. Get a save with all four tournaments unlocked: Los Santos, San Fierro,
   Las Venturas and the airport air races. Ask the user for one if none of
   slots 1–7 qualifies, and record which slot or V1 checkpoint you used.
   Record which venues are locked in any save you try. That is evidence
   too.
2. Start the game and load that save, then start the trace from the repo
   root:

   ```
   python tools/satrace/sa_race_trace.py --out games/gta-sa/research/logs/<scenario>.tsv
   ```

   Use one log per scenario. While playing, type short notes into the
   trace's console and press Enter. Note each visible moment, for example
   `menu open`, `picked Little Loop`, `countdown 3`, `GO`, `lap 2`,
   `crossed final checkpoint`, `results shown` and `control back`.
3. The trace logs these events:
   - script threads starting and stopping (`THREAD+`, `THREAD-`)
   - the mission-passed key (`PASSKEY`)
   - globals 121, 352, 2209 and 2300–2326 (`GLOBAL`)
   - menu, pause and fade flags (`FLAGS`)
   - every mission-local change while `CPRACE` runs (`LOCALS0` then `LOCAL`)
   - the player's state, vehicle model and position every 250 ms (`POSE`)

   `gta_ms` comes from an unverified timer address. Check that it advances
   in-game and freezes while paused, and say so in your report.

## Scenarios

Run each one at least once. Run the first two twice from the same loaded
save.

| # | Scenario | Why |
| --- | --- | --- |
| 1 | Little Loop (native 01), **first** win | Baseline: setup, countdown, GO, laps and finish |
| 2 | Little Loop again, **repeat** win | Must be detectable even though the first-win global no longer changes |
| 3 | Little Loop, finish **not first** (let AI win) | Is a lower placing observable as a finish, distinct from a loss? |
| 4 | Little Loop, **wreck** or leave the car until the race fails | Failure path |
| 5 | Little Loop, **abort** with the in-game cancel or by walking away | Abort path and cleanup |
| 6 | A San Fierro course, e.g. Dirtbike Danger (09) | Second venue and group 1 |
| 7 | An air race: World War Ace (19), plus one helicopter course (22–24) | Air completion rules |
| 8 | Lowrider Race (00) or Badlands A/B (07/08) from the tournament menu | Story-rematch courses run as tournament races |
| 9 | Sit in the course menu without choosing, then back out | Menu state without a race |
| 10 | Let a race time out, if any course has a limit | Timeout path |

## Questions to answer

Answer each with the evidence: log file, timestamps and local or global
indices. Mark anything you inferred rather than observed.

1. **Markers.** Give the world position of each of the four tournament
   markers from `POSE` when the menu opens. What must be true to enter one
   (vehicle, wanted level, time, story flags)? What do globals 121 and 2209
   do when you step in?
2. **Course menu.** Which global or local holds the highlighted course?
   Confirm that 352 is the selected native ID. Which value changes when you
   confirm a course? Which keys confirm and cancel? How long do the menu and
   the setup before the countdown take?
3. **Thread lifecycle.** Give the order and timing of `TRACE` and `CPRACE`
   (and any other threads) starting and stopping. Cover marker, menu,
   confirm, countdown, race, results and cleanup, for a win and for a
   failure.
4. **Countdown and GO.** Which `CPRACE` local marks the countdown and which
   flips when player control is released? Do the opponents and the race
   timer start on that same frame? Note the `gta_ms` of GO.
5. **Race progress.** Which locals hold the current checkpoint, the current
   lap, the total laps, the player's place and the race timer? Show sample
   values from scenario 1.
6. **The finish event.** This is the most important question. Find a local
   or global that changes exactly once when the player crosses the final
   checkpoint on the final lap:
   - Does it change for a first win (1), a repeat win (2) **and** a lower
     place (3)?
   - Does it stay unchanged for a wreck (4), an abort (5) and a timeout (10)?
   - Does the same signal work for an air race (7)?
   - How long does it stay readable before `CPRACE` ends or clears it? The
     current poll is 25 ms; give the shortest window you saw.
   - What do the pass key and `RACES_WON` (2300+n) do on a repeat win?
7. **Place.** Can a lower place be told apart from a loss at the moment of
   finishing? Which value shows the place?
8. **Cleanup.** After the finish, what is the order of results text,
   control release, thread end and any reward? Does any value reset that
   we would read too late?
9. **Holding before GO.** Is there a moment after the cars are on the grid
   and before control is released where the countdown waits on a script
   timer? GhostRun could pause the whole simulation there. Name the local
   or timer involved, and say whether pausing the game (Esc) during the
   countdown visibly freezes the countdown.

## Report

Write your findings to `games/gta-sa/research/phase1-findings.md` and keep
the raw logs in `games/gta-sa/research/logs/`. Lead with a table answering
questions 1–9 in a sentence each, with evidence links below it. List any
course where the observed behaviour differs, and anything you couldn't
test and why. If the finish signal in question 6 doesn't exist as asked,
say so plainly and describe the closest signal you found. The plan treats
that as a product decision, not something to paper over.
