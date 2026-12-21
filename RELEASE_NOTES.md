# GhostRunSA · Host only and the GTA pause menu

**Protocol 22 · GTA San Andreas 1.0 US · Win32**

You can now organize a race for up to seven runners without joining it.
During gameplay, open **Esc → GhostRun** to set up a room or change the
segment. **F6** opens quick actions while you play. Pressing F4 alongside
GTA's F3 replay key no longer opens a GhostRun menu during gameplay.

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
| F10 | Start the countdown as host |
| F4 | Open GhostRun on the title screen only |

Pausing before GO withdraws a runner's ready vote and cancels an active
countdown. The verified starting position stays held while the pause menu
is responsive. Resume and press F9 again. After GO the race clock keeps
running through pauses.

If another mod occupies the pause entry or the required menu hooks are
unavailable, use **F6** for the full in-game menu.

## Upgrade

Everyone in the room needs the same build. Close GTA, extract the ZIP and
replace `GhostRunSA.asi` beside `gta_sa.exe`. Keep your existing INI files.
The checkpoint pack is unchanged. For first-time setup, see `INSTALL.txt`.

- **Full ZIP** includes all 131 V1 checkpoints.
- **No-pack ZIP** is for players who already have the pack or use personal saves.

Only join rooms you trust. Shared saves and an optional `replay.rep`
download automatically. Back up any personal save in slot 8 before using
it for practice.
