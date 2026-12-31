# Hitman: Blood Money research

Notes for a GhostRun port, 2026-12-31. Work stopped that day with local ghosts
done: see the status in [README.md](README.md). Steps 1 to 3 of the suggested
order are finished, and steps 4 to 6 are not started.

Evidence labels used below:

- **Live**: read from the running Steam game with a read-only process handle.
- **Static**: found in the unpacked Steam executable.
- **SDK**: taken from ReHitman, which targets a different build. Layouts have
  matched wherever checked. Its addresses do not apply to Steam.
- **Open**: not established.

## Verdict

Feasible. The player, skeleton, clock, scene, difficulty and profile are all
readable. The ghost is drawn by the plugin itself, so the game's AI, collision
and saves never see it.

## Target executable

| | |
| --- | --- |
| Build string | `blood-build3-20060601-26089` at `0x7552C0` (Live) |
| File | 1,412,608 bytes, PE timestamp 1149172106 |
| SHA-256 | `b45bf59665f98b6547152218f33a0fe006836290f004960a49c37918f22d2713` |
| Image | base `0x400000`, size `0x5C8000`, no ASLR |
| Packing | PECompact 2, plus a `steam.dll` start-up call |

`testapp.exe` is the same file. The packed file has no readable code, so a
plugin must check signatures in memory, not on disk. An offline unpack matched
all 848 code pages of the running game.

ReHitman targets `blood-build3-20060616-26123`. LiveSplit scripts distinguish
Steam (`0x5C8000`) from Retail (`0x5C0000`); Retail is probably 26123. Support
Steam only and refuse any other build: runners use Steam (confirmed by the
project owner, 2026-12-31).

## Addresses (Steam 26089)

| What | Where | Evidence |
| --- | --- | --- |
| `g_pSysInterface` | `[0x81F820]` | Live |
| `g_pGameData` | `[0x81F83C]` | Live |
| Frame counter | sys `+0x44` | Live |
| Scene clock, 1024 ticks per second | sys `+0x48` | Live, 1023.4/s measured |
| Frame delta, seconds | sys `+0x50` | Live |
| Render size | sys `+0x84`, `+0x88` | Live |
| Engine database | sys `+0xB8` | Live |
| Scene file, e.g. `SCENES\M00\M00_MAIN.gms` | sys `+0x2BC`, text after a short prefix | Live |
| Time multiplier | sys `+0xB28` | Live |
| Player (`ZHitman3`) | game data `+0xA40`, vtable `0x78FE8C` | Live |
| Level control | game data `+0xA48` | Live |
| Profile block | game data `+0xA60` | Live |
| Difficulty (0 Rookie, 3 Professional) | profile `+0x5C04` | Live |
| `g_pRenderDll` | `[0x8ABA30]`, textures `+0x14`, materials `+0x1C`, mesh data `+0x20` | Static |
| Mesh handle to address table | `0x8C2E08`, 40,960 entries | Static |
| Scene objects (`ZGeomBuffer`) | `[0x8B90C0]`, pool `+0xC`: object size, count, objects, reuse counters | Live |
| Objects attached to bones | player `+0x84`: count `+0x14`, entries `+0x18` | Live |
| Mesh handle of an object | geometry `+0x68` | Static |
| `ZTextureManagerD3D` vtable | `0x762E3C`, textures from `+4`, 0x44 bytes each, Direct3D object `+0x2C` | Static |
| Per-frame `RunMainOnce` | `0x4547C0` | Static |
| `ZSavePC` vtable | `0x7A188C` | Static |
| `ZHM3Actor` vtable | `0x795334` | Static |
| `ZRenderWintelD3D`, `ZDirect3DDevice` vtables | `0x7628EC`, `0x76319C` | Static |

The executable keeps C++ RTTI for 1,410 classes, so more vtables can be found
by name.

sys `+0x5C` reads 60 even at 144 fps. Use the frame counter for real frame rate.

## Player pose

- Player `+0x4` is its base geometry, named `Ground`. That object's parent
  (`+0x50`) is `Hero`: 3x3 matrix at `+0x0`, world position at `+0x24`. (Live)
- Y is up. Units look like centimetres.
- Animation model at player `+0x6C`. Final bones at model `+0x294`:
  99 records of 48 bytes, each a 3x3 matrix and a position relative to the
  player. (Live)
- SDK bone IDs 0 to 25 cover the body, 26 to 55 the fingers. The records are not
  in ID order. By SDK layout the model holds index-to-ID (16-bit) at `+0x8` and
  ID-to-index (8-bit) at `+0xC`. The plugin checks that both agree and otherwise
  shows a standing figure. **Open**: confirm live.
- Matrix rows are stored in reverse: Z axis, Y axis, X axis (code at `0x435F20`
  and `0x435FA0`). The parents above `Hero` were all identity in M00.

## Camera

- Main camera: `[g_pGameData+0x6978]`, vtable `0x78CF5C`, set by its constructor at
  `0x5E1100`. Base geometry at `+0x4`, like the player. (Static)
- Flags `+0x2C`, horizontal field of view in radians `+0x40`, view aspect `+0x174`,
  viewport in pixels `+0x190`.
- Projection is built at `0x488D5A`: X scale `1/tan(fov/2)`, Y scale the same times
  viewport width / height / view aspect. X points right, Y up, Z forward.

A full skeleton is 4,752 bytes and does not fit the 1,356-byte snapshot. The
26 body bones as packed quaternions take about 208 bytes. Fingers can stay in
a default pose.

## Missions

The profile uses campaign order, not folder order. Note M02. (Static)

| Index | Folder | Mission |
| --- | --- | --- |
| 0 | M00 | Death of a Showman |
| 1 | M01 | A Vintage Year |
| 2 | M03 | Curtains Down |
| 3 | M04 | Flatline |
| 4 | M05 | A New Life |
| 5 | M06 | The Murder of Crows |
| 6 | M02 | You Better Watch Out |
| 7 | M08 | Death on the Mississippi |
| 8 | M09 | Till Death Do Us Part |
| 9 | M10 | A House of Cards |
| 10 | M11 | A Dance with the Devil |
| 11 | M12 | Amendment XXV |
| 12 | M13 | Requiem |

M07 does not exist. Scenes end in `_premission`, `_main`, `_postmission` or
`_news`. Scene changes give natural splits. Each mission also has its own
script DLL, which loads and unloads with the level.

## Profiles

Location: `Documents\Hitman Blood Money\Profiles\<name>\`

| File | Size | Contents |
| --- | --- | --- |
| `Profile.pro` | 24,208 | Progress, money, upgrades, difficulty, controls |
| `Settings.dat` | 512 | 256 bytes of options, 256 of controls |
| `SaveInfo` | 72 | Three mid-mission save slots |
| `SaveGame#n.control`, `.data` | varies | Mid-mission save |

`Profile.pro` layout:

- `+0x0`: name, 64 bytes. The game builds the folder path from it.
- `+0x40`: four difficulty records of `0x16F0` bytes. Inside each: completed
  mask `+0x8`, unlocked mask `+0xC`, last level `+0x20`, current level `+0x24`,
  money `+0x34`, notoriety `+0x38`.
- `+0x5C04`: active difficulty.
- `+0x5C8C`: 256 bytes of control bindings.

ReHitman's load code checks only the file size, no checksum. **Open**: confirm
on Steam by loading an edited profile.

### The supplied profiles

From `build/BM Profiles`:

| Profile | Difficulty | Completed | Next unlocked | Money |
| --- | --- | --- | --- | --- |
| Any | Rookie | M00 | A Vintage Year | 1,175,000 |
| ProSA | Professional | M00 | A Vintage Year | 225,000 |
| Low Upgrades | Rookie | first 4 | A New Life | 245,000 |
| Mid Upgrades | Rookie | first 6 | You Better Watch Out | 785,000 |
| Max Upgrades | Rookie | first 8 | Till Death Do Us Part | 900,000 |

- `Any` and `ProSA` fit full-game starts. The upgrade profiles look like
  practice sets for single levels.
- `Any` also holds a mid-mission save of A Dance with the Devil. It looks like
  a leftover. Leave it out of a pack.
- Missions after the tutorial show times under two seconds, so those
  completions were not played normally.

### Sharing them

- Send only `Profile.pro`. Keep each runner's own bindings at `+0x5C8C` and
  their own `Settings.dat`.
- Install into a dedicated profile folder with a matching name. Never overwrite
  a personal profile. This avoids the Vice City slot 8 problem.
- 24,208 is not a multiple of 1 KiB, which the transfer code assumes. Pad the
  block to 24 KiB.
- `GRPACK1` has no game identifier. Add a versioned format with one first, as
  `core/README.md` requires.

## Race rules

From the speedrun.com API. The rules, guides and resource pages refused
automated access.

- Full game runs from A Vintage Year through Requiem. A save that skips Death of
  a Showman is allowed.
- Main categories: Any%, PRO/SA, Any% NG+. Levels: Any%, Silent Assassin.
- Any%: starts when the Vintage Year cutscene is skipped and 47 can move. Ends
  when control is lost after the last Requiem kill.
- PRO/SA: starts on the first controllable frame. Ends on the frame before the
  final Requiem cutscene.
- Default timing is real time without loads. Loadless is preferred, not required.
- **Full-game runs above 60 fps have been banned since 2022-06-12.** Level
  boards separate 60 fps from uncapped. PCGamingWiki ties physics and logic to
  60 fps. This installation ran at 144 fps.

GhostRun should show the measured frame rate, offer a 60 fps limit and share
that setting with the room.

GhostRun is for races, not submissions. It is openly an injected plugin with a
permanent on-screen notice. The project owner will ask the moderators whether
personal bests set in races can count.

## Mapping to the core

| Core step | Blood Money |
| --- | --- |
| Load plugin | Ship a `dinput8.dll` proxy. The game imports only `DirectInput8Create` from it and currently loads the system copy. |
| Observe | Scene name, level control, frame clock |
| Start | Hold after `_main` loads, release at GO. SDK `PauseScene` or `FreezeScene` |
| Splits | One per mission, then the final kill in Requiem |
| Pose | `Hero` matrix plus 26 bones. Space identifier is the scene, so ghosts show only in the same scene |
| HUD | Drawn just before the only `IDirect3DSwapChain9::Present` call, by redirecting that call at `0x48BC94` |
| Protocol | New protocol byte |

Install hooks in `DllMain`. When the packer loads `DINPUT8.dll`, the code is
already unpacked.

Never replace entries in the Direct3D tables. The first build put its own
`Present` there and crashed at once: the crash dump shows about 8,800 nested
calls inside Steam's overlay and a stack overflow. DxWnd was loaded too. Outside
the game, the same hook with `gameoverlayrenderer.dll` loaded also crashed after a
device reset or a second device, but without the overflow, so the exact sequence
is not proven. Redirecting the call site survived both cases. Test every
Direct3D hook with the real overlay loaded.

GhostRun's overlay keeps no device resources, so it needs no `Reset` hook. Avoid
proxying `d3d9.dll`, which other wrappers commonly use.

## Drawing the ghost

1. **Engine object.** Create a plain skinned object (`ZLNKOBJ`), not a
   `ZHM3Actor`, give it 47's mesh and write its bones. Materials and lighting
   come free. It must stay out of collision, AI and mid-mission saves.
   SDK entry points: `ZGROUP::CreateGeom`, `ZLNKOBJ::CopyGeometryFrom`.
2. **Own Direct3D 9 draw.** Capture 47's mesh and skin it in the plugin. Gameplay
   is untouched, but shaders, depth and lost devices become our work.

The plugin uses option 2. It only reads the game, so the ghost cannot affect
guards or saves. The mesh and material data stay in memory after loading, in the
same layout as the level's `.PRM` and `.MAT` files:

- A mesh header has type 7. Its property table leads to the skeleton: 99 bones for
  47, their parents and rest positions. Its object table lists the parts.
- 47's parts are weighted meshes. Detail bit 1 marks the closest version, which has
  1,919 vertices and 2,663 triangles in M00.
- A vertex is 52 bytes: position, three weights (the fourth is the rest up to 1),
  four bone numbers times three, normal, color, texture position, tangents.
- Bone numbers count within the part's own palette, a list of runs of skeleton
  bones measured in floats.
- Indices are triangle lists, each with its length in front.
- The texture is the material's enabled `mapDiffuse`.

A bone moves the mesh by its current transform times the inverse of its rest
transform.

### Held items

- An entry in the player's attachment list is 56 bytes: object reference, bone ID,
  rotation and offset. IDs 31 and 32 are the right and left hand attachers. The
  item's place is bone x inverse of the skeleton's correction for that bone x offset.
- Reference to object: subtract 1; the remainder by the pool's count is the slot, and
  the quotient must match the slot's reuse counter.
- An item is a group. Its first child is at `+0x3C` of the item, the next sibling's
  reference at `+0x5E` of the scene object, the owner at `+0x60`. Control bits
  `0x2E00` mark helpers and hidden objects.
- Weapon parts are rigid (kind 2): 40-byte vertices, one bone at `+0x3C`. Every
  upgrade is in the same mesh. The mask at `+4` of the weapon's own attachment object
  lists the bones that are not shown.

## Suggested order

1. Proxy DLL, build check, frame hook and a text overlay.
2. Record and replay a pose locally as a simple marker.
3. Draw the ghost with 47's own model and held items.
4. Profile install, level start, hold and GO.
5. Splits and loadless timing, compared with LiveSplit.
6. Rooms through the existing core.

A single-level race is the best first release. It avoids mission transitions
and matches the level leaderboards.

## Other open checks

- Exact Steam functions for loading a level and a profile.
- Whether the hold also stops the scene clock and animation.
- Finish signals for each mission, including Requiem slow motion.
- Load flags. LiveSplit scripts disagree on which to use.
- Alt-Tab and resolution changes with hooks installed.

## Sources

- [ReHitman](https://github.com/ReGlacier/ReHitman) and its
  [archived predecessor](https://github.com/DronCode/ReHitman). Neither contains a
  licence for its own code. Use them as reference and do not copy code.
- [Kennert007's autosplitter](https://github.com/Kennert007/Hitman-BM-AutoSplitter)
- [LiveSplit.BM](https://github.com/HarryPearce/LiveSplit.BM)
- [cursedtoast's autosplitter](https://github.com/cursedtoast/Hitman-Blood-Money-Autosplitter)
- [BMEdit](https://github.com/ReGlacier/BMEdit), a level and model viewer
- [speedrun.com API](https://www.speedrun.com/api/v1/games/hitmanbloodmoney?embed=categories,levels,variables)
- [PCGamingWiki](https://www.pcgamingwiki.com/wiki/Hitman:_Blood_Money)
