# GhostRunSA 0.0.18-alfa | F6 menu, HUD scaling and ghost fixes

**Protocol 37 | GTA San Andreas 1.0 US | Win32**

Update `GhostRunSA.asi` on every PC. You can keep your save packs and INI
files from 0.0.17-alfa. If you used **80%** HUD size, choose **100%** in
this build to keep the same size.

- The **F6** menu now matches the pause menu. Pressing Escape from F6 and
  resuming the game restores movement.
- **F6 > Adjust HUD and ghost** lets you scale the HUD from 50% to 200% in
  10% steps. Text stays readable at small sizes, and the HUD and F6 menu
  compensate for stretched game windows.
- Local replays and live ghosts now show the rider on bikes and quads,
  and the jetpack on the player's back.

# GhostRunSA 0.0.17-alfa | Trucking, ghost colours, HUD settings and gestures

**Protocol 37 | GTA San Andreas 1.0 US | Win32**

Update `GhostRunSA.asi` on every PC. The full ZIP includes all three save
packs. You can keep the packs and INI files from 0.0.16-alfa.

## Routes

- Choose **Trucking** with the RaceStarts save. **First level** selects
  level 1 through 8. **Goal** selects how many consecutive deliveries to
  run. Exit the truck after each successful delivery to return to the
  marker while another split remains. Reloading slot 8 resumes the current
  level and keeps the clock running.
- **All hotdogs** starts a New Game and ends when you have bought from all
  14 chilli dog stands and 6 hotdog vans. Each vendor counts once.
- **Unique Stunts** shows discoveries and landings separately. GhostRun
  also reads the individual jump flags to catch a delayed stat update.
  The full route still requires 69 landings and all 70 discoveries.
- The BMX and NRG-500 practice starts reset the follow camera after loading
  and clear mouse movement left over from the menu.

## Controls and timing

- **Esc > GhostRun > Ghost and display > Ghost opacity** adjusts other
  runners and their name tags in 10% steps. At 0% the radar arrows remain.
- In the same menu, adjust the size, opacity, background and corner of the
  live clock and standings. The settings persist in `GhostRunSA.ini`.
- **F6 > Adjust HUD and ghost** changes the HUD live during gameplay.
- Appear to others as Big Smoke or one of 30 more characters. Choose
  **My ghost** there or in **Player settings**, also from the lobby.
- Pick your own ghost colour in the same places, with hue, saturation and brightness.
  Other runners see it on your ghost, name tag and radar arrow. **Auto**
  keeps the seat colour.
- Each runner's ghost and name tag match their arrow on the radar and
  full map. Arrows keep updating while the pause map is open.
- On foot in free roam or after finishing, hold **F7** and select a gesture
  with the mouse or Left / Right. Release F7 to play it. Backspace cancels.
  Scroll or press Up / Down to switch between six pages: **Gestures**,
  **Casual**, **Reactions**, **Memes**, **Finish** and **Party**. All 36
  gestures use the game's own animations. Dances repeat until F7 or another
  gesture. Each player chooses whether to see gestures marked NSFW.
- The ZIPs no longer contain GhostRunPack.exe. It is a separate, optional
  download for making your own packs, updated only when it changes.
- **Stop race** keeps the menu open. Numeric goals wrap from the maximum
  to 1 with Right and from 1 to the maximum with Left.
- The clock, splits, gaps and results show hours starting at 1:00:00.000.

# GhostRunSA 0.0.16-alfa | Race retries, live progress and courier starts

**Protocol 36 | GTA San Andreas 1.0 US | Win32**

Install the same `GhostRunSA.asi` on every PC. When updating from
0.0.15-alfa, replace `RaceStarts.grpack` for the new courier starts.
The ZIP includes all three save packs. You can keep your existing
`V1.grpack`, `SideMissions.grpack` and INI files.

## Races and challenges

- After a crash or failure, **load the same slot 8** to retry the selected
  street or air race from RaceStarts. The clock keeps running and earlier
  finishes stay on the board. Race lists resume at the current leg.
  You can also exit the vehicle after a failure to retry.
- Offline practice launches the selected street or air race on load.
  During a run, **Any race win** remembers the last course you started.
- Any finish position counts in named street and air races, 8-Track
  and Dirt Track. Kickstart and Blood Bowl still require a win.
- Stadium events and Trucking start at their markers. The Las Venturas
  stadium uses the weekday for the selected event.
- Chiliad offers each course individually, an ordered three-win series
  and a custom list. Dismount to return to the summit between attempts.

## Starts and live progress

- LS, SF and LV Courier each have a dedicated save near the shop.
  Choose one to four runs and compare deliveries on the current run.
- Compare checkpoints across all laps in road and air races, Chiliad,
  8-Track and Dirt Track. Kickstart shows points and Blood Bowl shows
  time. Paramedic, Firefighter and Vigilante show progress within a level.
- End of the Line records a separate split for each of its three parts.
- **More weapons** opens the second equipment page. Customize each slot
  or choose **All 12 slots**. Satchel charges include a detonator.

## Multiplayer

- Alt+Tab keeps the player on the roster. RC ghosts follow the remote model.
- Results close after ten seconds. Choose **Show results** to reopen them.
- Removed the clock difference warning. Packets outside the ten-second
  window are still ignored. A late packet no longer blocks room readiness.

# GhostRunSA 0.0.15-alfa | Corrected saves and solo starts

**Protocol 32 | GTA San Andreas 1.0 US | Win32**

**Shoutout to Adsharega for fixing all nine saves in this release!**

Use the same updated `GhostRunSA.asi` on every PC. Hosts and offline players
should replace `V1.grpack` and `RaceStarts.grpack` from the full ZIP.
`SideMissions.grpack` is unchanged.

- **Story** now uses the corrected save for 059 N.O.E.
- **Races and schools** has dedicated saves for Driving, Bike, Boat and
  Flight School in `V1.grpack`. Flight School and story mission 058
  Learning to Fly have separate starts.
- **Street and air**, **Chiliad**, **BMX** and **NRG-500** use the four
  corrected starts in `RaceStarts.grpack`.
- **Solo starts** work again when slot 8 contains a recognized race or
  challenge save and its `.grstamp` file is missing. GhostRun backs up the
  old practice save before replacing it. Unrelated saves stay protected.
- If the host still needs to share a segment, **Review segment** reopens
  setup. The lobby explains when a protected slot 8 blocks sharing.

# GhostRunSA 0.0.14-alfa | Race starts, Chiliad and multiplayer results

**Protocol 32 | GTA San Andreas 1.0 US | Win32**

Hosts and offline players need the updated `RaceStarts.grpack`.
All runners and hosts need the same updated ASI.

- Entering a built-in GTA cheat during a run gives that runner a DNF
  for the segment or current tournament leg. Other runners keep their times.
- Street and air races, tournaments and bike challenges now select their
  practice starts automatically from V1. Race and Chiliad starts use
  the original 0.0.11-alfa saves.
- Named street and air races in **Races and schools** launch the selected
  course from **Street and air** before the shared countdown.
- Guests can choose **Ready** from the pause menu after each segment syncs.
- Mission tracking continues during black camera fades, including the end
  of **Wu Zi Mu**. Brief gaps in runner updates no longer turn a later
  finish into a DNF.

# GhostRunSA 0.0.13-alfa | DLC Missions, Big Smoke and school starts

**Protocol 32 | GTA San Andreas 1.0 US | Win32**

Use the same ASI on every PC. The full ZIP includes `V1.grpack`,
`SideMissions.grpack` and `RaceStarts.grpack`. The NMG `V1.grpack` from
0.0.12-alfa still works.

- In **Segment setup**, select **Route** and press **Right** once from
  **Story** to reach **DLC Missions**. Story covers missions 001 through
  086. The mission picker and split editor follow the selected route.
- Choose **087–089** for Zero, **090–093** for Cesar or **094–099** for
  Heist. Pick a later **Finish** to time several missions. The **DLC +REP**
  save includes the Farewell My Love F3 replay for all 13 starts.
- Choose **Story > Start > 001 Big Smoke** to start a New Game. Leave
  **Finish** on Big Smoke or choose a later mission, then **Share route**.
  The opening counts from GO. Slot 8 and your F3 replay stay untouched.
- Open **Races and schools > Goal > Search** to find a goal by name or
  number. Try `school`, `air` or `stadium` to filter the list.
- Bike School starts inside the room by the TV. Boat School starts in
  the Bayside office with a direct path to the marker. Driving and Flight
  keep their existing starts. Personal slots and custom packs keep theirs.
- The standings show each runner's current challenge and split time.
  Driving has 12 splits, Bike 6, Boat 5 and Flight 10. Replaying a test
  keeps your previous progress.

# GhostRunSA 0.0.12-alfa | NMG saves and replay sharing

**Protocol 30 | GTA San Andreas 1.0 US | Win32**

Use the same build on every PC. Hosts and offline players should replace
`V1.grpack` and `RaceStarts.grpack` with the files in the full ZIP.

- The new V1 pack has 85 NMG starts from Ryder to End of the Line Part 3.
  The picker follows the new numbering and has a single story route.
- Each start shares the [matching F3 replay](README.md#practice-segments).
  Farewell My Love itself uses Badlands. The next start and all later
  starts use Farewell My Love.
- GhostRun recognizes previous V1 saves in slot 8 and backs them up before
  replacing them. Personal saves remain protected.

# GhostRunSA 0.0.11-alfa | Bike challenges and race tournaments

**Protocol 29 | GTA San Andreas 1.0 US | Win32**

Use the same build on every PC. Existing save packs and relay setups still work.

- In **Segment setup**, choose **Route > Challenges** and a starting save.
  Select **BMX Challenge** or **NRG-500 Challenge** under **Goal**, then
  **Share save**. Get on the bike after GO. The board tracks rings in the
  current attempt. The clock keeps running through retries.
- On Mount Chiliad, race for one win or all three. Open **Courses** under
  **Chiliad (custom)** to race a single downhill course or arrange up to
  three in any order. If you lose, retry the same course.
- The full ZIP includes [RaceStarts.grpack](README.md#racestarts-practice-pack)
  alongside `V1.grpack` for air races, Chiliad, BMX and NRG-500. The host can
  place `RaceStarts.grpack` beside `GhostRunSA.asi` and press Left from
  V1 on the **Save** row. Guests receive the selected save automatically.
- **Race tournaments** is experimental. To enable it, set
  `RaceTournaments=1` under `[Development]` in `GhostRunSA.ini` before
  launching GTA. Use a save with tournament markers unlocked. Build a
  list of up to 25 races. Each round starts together and the next race
  loads once everyone finishes. The board tracks completed races and total
  race time. After the last race, runners return to the lobby.
- Hiding the GhostRun HUD now keeps player arrows on the radar and map.
- Fixed a potential crash when helicopter searchlights appear while the
  game is frozen for the start countdown.

# GhostRunSA 0.0.10-alfa | New Game routes

**Protocol 26 | GTA San Andreas 1.0 US | Win32**

- Choose **Segment setup > Route > Share route** in a lobby. All tags,
  snapshots, horseshoes, oysters, all 250 collectibles, 69/70 Unique Stunts,
  Taxi, Paramedic, Vigilante, Firefighter and LS Courier start on New Game.
- Start and Reset work from the lobby without touching slot 8 or replay.rep.
  The clock includes the intro from GO, even if you skip to CJ's house.
- The default Unique Stunts goal requires 69 successful jumps and all 70 discovered in
  either order. The HUD shows **Find last jump** when only discovery remains.
- Adjust **Goal** before sharing a route. Emergency missions default to
  level 12 and LS Courier defaults to four completed runs.
- Use the same build on all PCs. The existing relay, save packs, Trucking
  and race routes stay compatible. SF and LV Courier are deferred.

# GhostRunSA 0.0.9-alfa | In-game player settings

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

- Open **GhostRun > Player settings** from the main menu, pause menu or
  lobby. Select **Nickname** or **Relay**, type or paste with Ctrl+V,
  and press Enter to save. Esc cancels an edit.
- Your new nickname appears in the current lobby. Changing the relay
  leaves the current session connected. Select **Relay**, press Backspace
  and then Enter to make LAN the default again.
- GhostRun saves the edited field in `GhostRunSA.ini` beside the plugin.
  It creates the file if needed and keeps existing advanced options.

# GhostRunSA 0.0.8-alfa | Warm menu theme and return to GTA

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

- GhostRun has a new orange ghost emblem, tangerine highlights, cream
  text and warm charcoal panels. Lobby and mission controls stay in place.
- Returning to GTA's main or pause menu consumes the click or key release
  that closed GhostRun, preventing the same input from reopening it.
- Camera inversion no longer reverses the menu cursor. GhostRun ignores
  stale mouse movement when switching back to GTA with Alt+Tab.

# GhostRunSA 0.0.7-alfa | Mouse controls and lobby redesign

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

- Open GhostRun from the main menu or pause menu. Hover, click, scroll
  and right-click to go back. The arrow keys and Enter still work.
- The lobby shows up to eight players, their roles, ready checks and
  round-trip times to the host. A dash indicates no measurement.
  The two columns of actions change with your role and race status.
- Browse lobbies by name, lock icon and player count. Click the name
  and password fields to edit them. Passwords stay masked.
- In segment setup, click the arrows beside a value or click **Start**
  or **Finish** to search. Type a name or number and click a match
  directly. Use the wheel to page through missions and lobbies.
- GTA draws the menus with its own fonts, background and cursor.
  The previous menu layout remains available automatically if another
  mod owns the drawing call. F6 and the racing HUD are unchanged.
- The optional ping exchange works with the existing relay and protocol.
  Use this build on both sides for ping readings.

# GhostRunSA 0.0.6-alfa | Native menus and mission search

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

- The main and pause menus put the actions for your role first.
  Players shows a short roster. Open it for all eight seats.
- Choose **Start** or **Finish** in segment setup. Select **Search**,
  type a name or checkpoint number and press Enter. Pick a result or
  page through the list with Left and Right.
- **More settings** groups story splits, loadout and the title menu's
  reference ghost. Side activities still use Save and Goal.
- Find private invitations under **Private rooms**. In the pause menu,
  **Lobby options** groups role and leave controls. **Ghost and display**
  contains export and HUD options. F6 and the racing HUD are unchanged.

# GhostRunSA 0.0.5-alfa | Lobby browser

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

- Choose **Create lobby** on the title screen or under **Esc > GhostRun >
  Room**. Name your lobby, pick LAN or Relay and optionally add a password.
- **Browse lobbies** shows names, occupied seats out of eight and a LOCK
  indicator. Select a lobby to join without exchanging codes. Use **Refresh**
  for a new snapshot and **Next page** to see more.
- Private rooms stay unlisted. Creating or joining a listed lobby leaves
  the clipboard and your saved private room alone.

For Internet browsing, update the server to this build's
`tools/relay/relay.py` and set the same relay on every PC. LAN discovery
uses UDP 29572 alongside the host's game port. Open lobbies let anyone
on that network or relay join and receive shared files. Only join trusted
hosts. Use a unique password for a friends-only session.

# GhostRunSA 0.0.4-alfa | Race starts and retries

**Protocol 25 | GTA San Andreas 1.0 US | Win32**

Everyone in a room needs the same build. Protocol 24 players can keep
playing together on 0.0.3-alfa.

- **Start race** now loads the selected slot 8 automatically from the
  lobby or pause menu. After sync, guests choose **Ready**. The host
  starts with **F10**. Solo runners can skip Ready. A **Host only**
  organizer stays in the lobby.
- A large **3, 2, 1** appears at screen center once all runners have
  loaded. A green **GO!** marks the start and disappears after a second.
- **Reset race** reloads the same segment for everyone racing.
  **Stop race** releases controls and keeps the room open for free roam.
  Both actions are available from the host's race controls, including F6.
- Finishing a race unlocks **Segment setup** immediately. You can review
  results and pick the next segment without resetting.
- Failed a mission? Reload the same slot 8 to continue racing. The clock
  keeps running through the load and completed splits stay recorded.
  A different save or New Game puts you in WATCH.

# GhostRunSA 0.0.3-alfa · Custom packs, Host only and the GTA pause menu

**Protocol 24 · GTA San Andreas 1.0 US · Win32**

You can now organize a race for up to seven runners without joining it.
During gameplay, press **Esc** and choose **GhostRun** between **Options**
and **Quit Game** to set up a room or change the segment.
**F6** opens quick actions while you play. Pressing F4 alongside
GTA's F3 replay key no longer opens a GhostRun menu during gameplay.

## Checking your version

The main menu, pause menu and GhostRun pages show the version and build ID
in the lower left, above SpeedrunSilentPatch. The ID matches the ZIP name
and the first line of `INSTALL.txt`. It stays hidden during gameplay.

## Solo runs and activity setup

- **Host and runner** can start alone. Share a segment and choose **Start
  solo** or press **F10** in the title lobby. Confirm slot 8 in GTA. The
  countdown starts after the verified load and fade. In gameplay, **F10**
  starts a solo countdown without an F9 vote. **Host only** still needs a guest.
- Taxi and other side activities now show **Save** and **Goal** without
  the story Start and splits rows. Use **Shift + Left / Right** on the
  V1 Save row to choose a different checkpoint.
- A hint explains that **Satchel** uses alternate San Fierro saves for
  checkpoints 42–64.

## V1 now includes F3 replays

`V1.grpack` replaces `GhostRunSA.v1`. It includes all 108 Main and 23 Satchel
saves from 2025 V1. Select **V1** under **Segment setup → Save** and pick
your route and start. **+REP** appears for five starts.

| Start | Included F3 replay |
| --- | --- |
| 002 Ryder | Big Smoke End |
| 007 OG Loc | Slow PCJ |
| 008 Life's a Beach | Fast PCJ |
| 029 Badlands | Sanchez |
| 039 Farewell, My Love | Sultan |

From the lobby or pause menu, the host shares just the selected entry.
Guests receive it automatically. Other V1 starts leave everyone's local
F3 replay untouched. To rebuild V1, drag the original `2025/V1` directory
onto GhostRunPack.exe and save the result as `V1.grpack`.

## Bring your own saves and replays

- Both ZIPs include **GhostRunPack.exe**. Drag a folder of saves onto it
  to create a `.grpack`. Drag a pack onto the tool to verify it.
- A save can stand alone or include a GTA F3 replay and a GhostRun
  reference ghost. Use matching names like `Ryder.b`, `Ryder.rep` and
  `Ryder.grr`, or put each set in its own mission subfolder.
- Place the pack beside `GhostRunSA.asi`. In **Segment setup → Save**,
  press **Left** from **V1**. Pick an entry and set your route
  and goals. Apply it offline or choose **Share pack entry** in the lobby.
- Guests receive only the selected entry. **+REP** replaces `replay.rep`
  after backup on every PC, including the host. Without it, everyone keeps
  their local F3 replay and the host sends none. **+GRR** adds a reference
  ghost at GO.

## Host a race without running

1. Create a room and switch **Role** from **Host and runner** to **Host only**.
   The role selector is in the title lobby and under **Esc → GhostRun → Room**.
2. Choose the missions, split order and starting conditions in **Segment setup**.
   Use **Share save** in the title lobby or apply the segment in the pause menu.
   Sharing still prepares the host's slot 8. The host can stay in the menu.
3. Each runner prepares or receives the save, loads **slot 8** manually in GTA
   and presses **F9** in gameplay. Check **Players** for ready marks.
4. Choose **Start countdown** or press **F10** from the lobby or the main
   GhostRun pause page. You can cancel the three-second countdown, check
   finish times in **Players** and use **Reset race** for another attempt.

The organizer keeps P1 and stays connected for the entire race. Only runners
count toward readiness and standings. The organizer sends no ghost or radar
marker. Roles lock during the countdown and race. Reconnecting restores
**Host and runner**, which still supports eight runners including the host.

## Controls

| Key | Action |
| --- | --- |
| Esc → GhostRun → Room | Create, join, reconnect, copy the room code, check players, change role or leave |
| Esc → GhostRun | Set up a segment, prepare a save, check results, export a recording or change HUD and Details |
| F6 | Open quick actions for racing, recording, playback, results and HUD visibility, or close the results table |
| F9 | Ready or withdraw during gameplay |
| F10 | Start solo or start the countdown as host |
| F4 | Open GhostRun on the title screen only |

Pausing before GO withdraws a runner's ready vote and cancels an active
countdown. The verified starting position stays held while the pause menu
is responsive. Resume and press F9 again. After GO the race clock keeps
running through pauses.

If another mod occupies the pause entry or the required menu hooks are
unavailable, use **F6** for the full in-game menu.

## Upgrade

Everyone in the room needs the same build. Both ZIPs use manual installation
and omit the PowerShell scripts. Close GTA, back up your current ASI, extract
the ZIP and replace `GhostRunSA.asi` beside `gta_sa.exe`. Keep your existing INI files.
Move the old `GhostRunSA.v1` to your backup. Copy `V1.grpack` beside the ASI
for hosting V1 starts or offline practice. See `INSTALL.txt` for first-time setup.

- **Full ZIP** includes `V1.grpack` with 131 saves and five replays.
- **No-pack ZIP** works for guests, personal saves, custom packs or a separate `V1.grpack`.

Only join rooms you trust. Shared saves and an optional `replay.rep`
download automatically. Back up any personal save in slot 8 before using
it for practice.
