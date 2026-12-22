# Native race tournaments in GhostRunSA

Implementation plan for San Andreas 1.0 US, 2026-12-22

**Route previews look feasible for all 25 races.** The installed game has a
named map texture for each entry. **Automatic launch looks feasible but still
needs a live test.** GTA uses one mission with a tournament selector. The
first prototype must launch the chosen course, synchronize the actual driving
start and detect a finish even on a previously won course.

## Status

- **Done (phase 2 groundwork)** — [Tournaments.h](Tournaments.h) catalogue,
  `Tournament` activity with `n + 1` list encoding and its own validation,
  per-leg `Route`, race list editor in F6 and the title menu (text preview
  only), catalogue in `setupId`, protocol 27, tests.
- **Hidden behind** `[Development] RaceTournaments=1` in GhostRunSA.ini until
  phase 1 lands. Tournament legs never finish yet and have no manual finish.
- **Done (phase 3)** — the one-based leg rides in progress `reserved[0]`
  (validated in `lan::valid`, stripped by `lan::Track`). `Live::Series`
  fixes the runners and seat names at the first launch and survives
  `releaseStart()`. Each leg reloads slot 8 in a fresh epoch. Later legs
  load only original runners. The barrier requires every runner to echo
  the leg after `courseArmed`. Load (30 s) and preparation (60 s) have
  separate deadlines. The core lobby takes a fixed roster, so watchers
  never vote, block or cancel. A runner gone past 30 s, or a seat with
  a different name, stops the list. The world runs while
  `courseToPrepare()` names a course, and holds once armed.
  `Plugin.cpp:830` already opens the frontend for an automatic load.
- **Done (phase 4)** — [RaceList.h](RaceList.h) `RaceListReferee`
  accepts finishes only from the fixed roster, for the setup, revision,
  race epoch and leg. It latches each seat once and seals each leg once.
  It returns Advance, or Complete on the last leg, and never wraps. A host
  Reset (new epoch) restarts the leg for everyone. A local retry keeps it.
  `Live::updateStandings` uses it instead of `feed.results` for lists, on
  title and world ticks. The host then reloads the next leg for the same
  runners in a fresh epoch. Stop and a lost runner come first and keep
  partial times. The HUD shows `1/3   Waiting for 2 runners   Next up …`
  after a finish. The end notice shows races finished and the total.
- **Phase 1, first cut (static evidence only)** — from
  [research/phase1-findings.md](research/phase1-findings.md).
  `observeTournament` reads CPRACE's L49 only when G121 = 1, G2209 is
  the venue and G352 is the course. A leg finishes on 13, or on 14 if
  the one-tick 13 fell between polls, after 11/12 was seen in that
  attempt. A place, repeat win or first-win global plays no part. Arming
  is passive: the runner drives to the marker and picks the course. The
  leg arms on L49 7–10, and the grid hold then freezes the countdown
  until shared GO. Preparation allows 180 s.
- **Still open** — live confirmation of every L49 state above, automatic
  launch (marker staging and menu confirm), the exact hold point and the
  skew of the native countdown after GO, a per-leg results page, vehicle and
  distance per course, native map textures, and a Live-level multi-PC
  simulation in GridTests.

## What players will do

1. The host opens **Segment setup > Race tournaments** from the title or pause
   lobby and chooses a shared save with tournaments unlocked. Offer a tested
   V1 default once verified. Keep personal and pack saves subject to the same
   in-game checks.
2. Browse by venue. Highlighting a race immediately shows its route, name,
   vehicle and distance. **Race only this** sets a one-entry list. **Add to
   list** appends to the draft. The host can preview, move or remove entries
   and see the numbered order before sharing. Guests can inspect the published
   order and maps under **View segment**.
3. Share once, ready up once and start once. For example, choose **Little
   Loop → Dam Rider → Heli Hell**. Everyone loads Little Loop. The first
   finisher sees **1/3 · Waiting for 2 runners · Next up Dam Rider**. Once
   all runners finish, GhostRun automatically prepares Dam Rider, waits for
   everyone at the start and releases them together. No trip to a flag,
   second vote or host click between races.
4. The last race ends in the usual results and unlocked setup. Retain the
   list and per-race times. One entry follows the same flow and ends after
   the first finish barrier.

**Proposed scoring rule** — crossing the final checkpoint on the final lap
counts, including behind GTA opponents. Air events count on course completion.
Rank the human runners by elapsed time. GTA's own road-race reward requires
first place, so verify that a lower-place finish is observable separately from
a loss or abandonment. If it isn't, flag this as a product decision before
switching to wins only. Preserve today's **Races and schools** first-win goals,
stadiums, schools and manual finish behavior separately.

## Evidence from the installed game

Read-only inspection of the local PC files, without running a mission.
The [requested tournament page](https://gta.fandom.com/wiki/Race_Tournaments_in_GTA_San_Andreas)
was inaccessible during planning. The [GTABase event guide](https://www.gtabase.com/gta-san-andreas/side-missions/race-tournaments)
cross-checks the four venues, course names, vehicles and win rules.

| Tournament | Menu group | Native IDs | First and last course |
| --- | ---: | --- | --- |
| Los Santos | 0 | 00–08 | Lowrider Race to Badlands B |
| San Fierro | 1 | 09–14 | Dirtbike Danger to Country Endurance |
| Las Venturas | 2 | 15–18 | SF to LV → LV Ringroad |
| Las Venturas Airport | 3 | 19–24 | World War Ace to Heli Hell |

- In `data/script/main.scm`, the four tournament marker branches in `TRACE`
  set tournament mode (global 121 = 1), select group 0–3 (global 2209) and
  issue `0417` with mission 35. The `CPRACE` menu bounds the selected course
  (global 352) to the group's range. These are SCM variable indices on the
  inspected build. Mission 35 also has other callers. Starting it alone
  doesn't identify a tournament race.
- The menu references `LD_RCE1` through `LD_RCE5` near file offset 1,089,189.
  The matching dictionaries in `models/txd` contain 256 × 256 textures
  `race00` through `race24`. For native ID `n`, use dictionary
  `LD_RCE{1 + floor(n / 6)}.txd` and texture `race%02d`. Venue boundaries
  differ from dictionary boundaries. Avoid the incomplete `LD_RACE.txd`.
- [Segment.h](Segment.h) already lists 16 road and six air events. Native
  00, 07 and 08 are Lowrider Race, Badlands A and Badlands B. Exercise their
  tournament versions independently of the story missions. Never use an
  index into `raceEvents` as a native ID. Exclude stadium IDs 25 and 26.
- Reference SHA-256 for the inspected `main.scm` is
  `601DEF3BAAE766CE6A23E2F0B9B48F6B33C9A64E2FC32EB4F22DDEA8B868B0FA`.
  Treat these findings as build-specific until checked in gameplay.

## Implementation order

### 1. Prove the game integration in solo play

Add a development-only trace and an SA-specific tournament adapter beside
[Missions.h](Missions.h). Keep observations read-only and dispatch game
actions on the game thread through [Plugin.cpp](Plugin.cpp).

- Manually enter Little Loop, a different venue, an air race and a story
  rematch. Trace marker prerequisites, menu confirmation, vehicle creation,
  countdown, control release, lap and checkpoint state, results and cleanup.
  Compare a first win, repeat win, lower placing, wreck, abort and timeout.
- Prototype the stock marker path on a verified slot 8 load. Stage the player
  at the correct unlocked marker, let `TRACE` run its setup, preselect the
  course and issue one scoped native confirmation after verifying the menu
  and selection. Check the actual course again before arming the timer. If
  marker staging is unreliable, test a local launcher reproducing the traced
  prerequisites and mission dispatch. Avoid editing game files, forcing
  unlocks or jumping into the middle of the script.
- Require the supported executable and matching script, an idle mission
  slot and a playable world. Reject a locked venue, wrong course, conflicting
  mission or preparation timeout with a specific reason. Restore input,
  camera and pause state on cancellation. Exercise native cancellation and
  cleanup before reload. Never terminate unrelated scripts.
- Find a stable point just before native GO where the whole simulation can
  be held. Allow scripts and streaming to run until then. Check that the
  player, opponents and native timer all stay still while networking works.
  Use the shared countdown to release that hold. Show one countdown and
  measure the difference between shared GO and first controllable frame.
- Capture a positive per-attempt finish event while the matching `CPRACE`
  instance owns the mission locals. Latch it before cleanup, once per attempt.
  The current 25 ms polling loop may miss a short event. Verify frame-level
  sampling or capture at the game update if needed. A pass key, first-win
  global, missing thread or generic failure alone is insufficient.

**Exit check** — launch the same course twice from one save, then switch to
an air course without manual selection. Demonstrate repeat finishes, correct
timing and clean cancellation. Keep automatic mode disabled on unsupported
builds. The preview picker can still serve existing race goals.

### 2. Add the catalogue, list editor and route preview

- Add a single SA catalogue keyed by native ID with venue, display name,
  vehicle, distance, preview lookup and optional legacy event mapping. Verify
  all 25 rows against GTA. Use a playlist of 1–25 entries with repeats allowed.
  Identify a leg by position so two consecutive Little Loops work.
- In [Segment.h](Segment.h), add a save-based activity, exclude it from
  `startsNewGame()` and keep `first`, source and save hash semantics.
  Reuse the fixed order storage via activity-specific accessors. Encode IDs
  as `n + 1` to reserve zero for padding. Validate count, range and zero tail
  separately from `StoryOrder::valid()`. Use a fixed single finish goal per
  leg. Clear incompatible fields on activity changes. Audit every
  `order.count` check that assumes story splits.
- Share the editor across [TitleMenu.h](TitleMenu.h) and
  [PauseMenu.h](PauseMenu.h). Use paged rows plus a square preview in
  [FrontMenu.h](FrontMenu.h) and [FrontDraw.h](FrontDraw.h). Support mouse,
  keyboard and Back to cancel draft edits. Preserve the text-only fallback.
- In [FrontNative.h](FrontNative.h), load the selected local dictionary
  through RenderWare, preserve the current dictionary and render state,
  and release owned references on page exit, world changes or device reset.
  Test title rendering before any save loads. Clear the old map immediately
  on selection change. Missing artwork shows the course details and
  **Preview unavailable**. Keep game textures out of the repo and network.

### 3. Publish one list and synchronize each start

- In [Lan.h](Lan.h), bump protocol 26, include the catalogue version and
  canonical order in `setupId`, and retain the 158-byte Segment, 1,356-byte
  State and 1,400-byte datagram limits. Republish edits and clear votes.
  Keep the published list, revision and save immutable while racing.
- Send a one-based current leg alongside the epoch in repeated host snapshots.
  One option is an SA wire progress type using one of the three reserved
  progress bytes. Validate and strip that field before passing ordinary
  progress to core. Keep zero for other modes. Guests echo the leg and epoch
  with readiness and finishes. Reject stale or out-of-range reports and
  guest attempts to select a course. Test packet sizes and mixed builds.
- In [Live.h](Live.h), capture the starting runner mask and seat identities
  once. Exclude the organizer. Reuse `beginLaunch`, `followHost`, slot 8
  verification and countdown acknowledgments with a fresh epoch per leg or
  reset. Reload the same save for each leg to isolate mission state and
  rewards. Do not redistribute it. Keep a separate series record across
  `releaseStart()` and `feed.begin()`. Ensure the world can request the
  next native load automatically, since `Plugin.cpp::dispatchLoad` currently
  expects an active front end. Test a transition while a finisher is paused.
- Extend the load barrier in [Start.h](Start.h) and `everyoneLoaded()` to
  require the selected native grid on every runner. Save verification alone
  cannot signal ready. Separate load and race-preparation deadlines. Apply
  the fixed roster to both SA and [core lobby](../../core/lobby/Lobby.h)
  checks, which currently count all connected players. Late arrivals watch
  until the series ends. A host-only session must advance from the title loop.

### 4. Advance exactly once after everyone finishes

Use a one-step route per leg. The SA tracker emits one timed finish for the
verified event. Disable manual completion for this mode. Store each runner's
first accepted time and show the finished count and next race on the HUD.

`Live::updateStandings` currently sets `finishPending` from `feed.results`.
[ResultsFeed](../../core/racing/Results.h) can finalize with offline runners.
Use a separate host decision for tournaments, shared by title and world ticks.

1. Accept finishes only from the active roster for the current setup, revision,
   epoch and leg after GO. Latch each seat once. Ignore duplicates and replays.
2. Wait until the nonempty finished mask equals the original runner mask.
   A failed attempt can retry the same course locally with its clock running.
   Preserve others' finishes. A missing runner blocks progression. After the
   disconnect grace period, stop with partial results and identify the missing
   runner. A replacement in that seat cannot inherit progress.
3. Seal the leg once and retain results before clearing its clock. On the
   final leg run normal completion. Otherwise keep setup locked, increment
   the leg, start a new load epoch and repeat the grid barrier automatically.
   Repeated packets must never launch twice. Stop takes priority over advance.
4. **Reset race** restarts only the current leg for all runners. **Stop race**
   cancels pending launches, releases holds and keeps the published list.
   A new Start begins at entry one. No automatic skip on a failed load.

## Acceptance tests

| Coverage | Required checks |
| --- | --- |
| Segment and LAN tests | Round-trip 00 and 24, repeats, full list, malformed IDs/count/padding, reordered setup, stale packets, protocol and size assertions. |
| Mission tests | First and repeat finishes, lower placing, last lap, air completion, wrong race, early exit, retry, duplicate events and unchanged legacy goals. |
| Grid and lobby simulations | Solo, organizer, two and eight runners. Delay one finish and one grid load. Assert zero early advances, exactly one next launch, no final wrap, no new vote. Test late join, seat reuse, disconnect, reset and Stop on the last finish frame. |
| Menu and live GTA checks | Compare all 25 maps to GTA at title and pause, including 05/06 and 23/24. Test missing textures, device reset, keyboard and mouse. Run road → air → repeated road on two PCs over LAN and relay. Record actual GO skew, cleanup and results. |

Run `python tests/run.py --core` and `python tests/run.py` from the repo root
after implementation. Update the player guide, release notes and protocol
references only once the live checks pass.
