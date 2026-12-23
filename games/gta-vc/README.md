# GhostRunVC

Race with up to eight players in GTA Vice City. Each runner plays their own
game and sees the others as collisionless ghosts. GhostRunVC shares its menus,
rooms and relay with [GhostRunSA](../gta-sa/README.md).

This is an early alpha for the **Japanese executable**. The plugin checks the
executable at startup and stays off on any other version.

## Install

Copy `GhostRunVC.asi` and `No SSU.grpack` into the `mss` folder inside the game
folder. The game's
own sound library loads `.asi` files from there. `GhostRunVC.ini`, room files
and save packs belong in the same folder.

Every runner needs the same build. The build ID appears at the lower left of
the pause menu and at the top right of GhostRun pages.

## Play

Open **GhostRun** from the title or pause menu.

| Key | Action |
| --- | --- |
| F6 | Quick menu: record, play, HUD |
| F9 | Ready |
| F10 | Host: start the race |

1. Set a nickname, and a relay for Internet play, in **Player settings**.
2. Choose **Create lobby**, or **Private rooms** for a room joined by code.
3. In **Segment setup** pick **New Game**, a personal save in slots 1 to 7, or
   a pack, then the start and finish missions. Share it with the room.
4. Runners choose **Ready**. The host presses **F10**.

New Game holds on a black screen until GO, so the opening cutscene counts.

## Practice saves

`No SSU.grpack` holds 34 Any% practice saves, from The Party to Keep Your
Friends Close. Segment setup opens on it.

- Choose **Start** and GhostRun picks the save for that mission.
- Press Left or Right on **Save** to pick a variant, such as another car for The
  Party, or one of the Misc saves at the end of the list.
- Back Alley Brawl and Jury Fury have no save of their own, so those start from
  the save before The Party.

Only the host needs the pack. Guests receive the save from the room. The saves
come from the No SSU collection by YBurakD. To rebuild the pack from that
folder, run this from the repository root:

```bat
python tools/packager/vc_pack.py "path\to\GTA Vice City No SSU Saves" "build\No SSU.grpack"
```

## Slot 8 is always overwritten

**Do not keep your own save in slot 8.** Every save segment, as host or guest,
replaces it without asking. New Game routes do not use it.

GhostRun first copies the old save beside it in `Documents\GTA Vice City User
Files` as `GTAVCsf8.b.<id>.grbak`. To get it back, rename that file to
`GTAVCsf1.b` or another free slot.

## Not included yet

Weapon loadouts, race lists, F3 replays in the save pack and a release ZIP.
