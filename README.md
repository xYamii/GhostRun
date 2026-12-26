# GhostRun

GhostRun brings synchronized races, live ghosts and split comparisons to
single-player games. **San Andreas 1.0 US** is the first playable integration.
**Vice City** (Japanese executable) is an early alpha. **GTA III** has an
initial PC build for next-mission races, practice saves and ghost playback.

[GhostRunSA player guide](games/gta-sa/README.md) | [GhostRunVC player guide](games/gta-vc/README.md) | [GhostRun III player guide](games/gta-3/README.md) | [0.0.12-alfa release notes](games/gta-sa/RELEASE_NOTES.md) | [Adding a game](core/README.md)

## Build

Use a Visual Studio 2022 **x86 Native Tools** prompt with C++17, the Windows SDK
and Python 3. Run these commands from the repository root.

```bat
msbuild GhostRunSA.vcxproj /p:Configuration=Release /p:Platform=Win32
```

This builds `build/Release/GhostRunSA.asi` and `GhostRunPack.exe`.
Build `GhostRunVC.vcxproj` the same way for `build/Release/GhostRunVC.asi`.
Build `GhostRunIII.vcxproj` for `build/Release/GhostRunIII.asi`.
Each plugin compiles the shared headers into its own binary.

## Test

```bat
python tests/run.py --core
```

The runner compiles a map race in a temporary directory containing only
the core and its test. It exercises a countdown, a local room, standings,
a small save and ghost playback without any game installation.

```bat
python tests/run.py --vc --vc-exe path\to\gta-vc.exe
```

This runs the core and Vice City tests. The optional `--vc-exe` also checks every
hook address against the Japanese executable.

```bat
python tests/run.py --iii --iii-exe path\to\gta3.exe
```

This runs the core and GTA III tests. Omit `--iii-exe` to run without game
files. Add `--iii-packs build\Release` to check both local practice packs.

For the full suite, place the released `V1.grpack` in `build/`. If you have the
NMG saves in `games/gta-sa/nmg save`, you can instead build the pack with
`python catalogue.py --pack build/V1.grpack` after compiling GhostRunPack.
Keep personal INIs and room codes out of the build directory.

```bat
python tests/run.py
```

This rebuilds all three games, runs the core and game simulations, exercises UDP and TCP
on loopback, and checks both release ZIP variants. For distribution use
`python package.py` or `python package.py --no-pack`.

## Source layout

| Directory | Responsibility |
| --- | --- |
| [core](core/) | Shared C++17 code for Windows plugins |
| [games/gta-common](games/gta-common/) | Vehicle poses, replay interpolation and radar markers |
| [games/gta-3](games/gta-3/) | GTA III hooks, gameplay menu, practice saves and next-mission races |
| [games/gta-sa](games/gta-sa/) | SA hooks, telemetry, missions, save validation, rendering and native menus |
| [games/gta-vc](games/gta-vc/) | VC hooks, telemetry, missions, save validation, rendering and native menus |
| [tools/relay](tools/relay/) | Shared Python relay, room generator and network tests |
| [tools/packager](tools/packager/) | Windows packager UI and SA file discovery |
| [tests](tests/) | Independent core fixture and integration tests for all three games |

The release scripts target SA. The current
SA build uses protocol 30 for the NMG checkpoint catalogue. All runners need
the same update to join these rooms. GRPACK1, GRR1 and the existing
relay framing remain compatible.
