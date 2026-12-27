# GhostRun

GhostRun brings synchronized races, live ghosts and split comparisons to
single-player games. **San Andreas 1.0 US** is the first playable integration.
**Vice City** (Japanese executable) is an early alpha.

[GhostRunSA player guide](games/gta-sa/README.md) | [GhostRunVC player guide](games/gta-vc/README.md) | [0.0.14-alfa release notes](games/gta-sa/RELEASE_NOTES.md) | [Adding a game](core/README.md)

## Build

Use a Visual Studio 2022 **x86 Native Tools** prompt with C++17, the Windows SDK
and Python 3. Run these commands from the repository root.

```bat
msbuild GhostRunSA.vcxproj /p:Configuration=Release /p:Platform=Win32
```

This builds `build/Release/GhostRunSA.asi` and `GhostRunPack.exe`.
Build `GhostRunVC.vcxproj` the same way for `build/Release/GhostRunVC.asi`.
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

For the full suite, put the released `V1.grpack`, `SideMissions.grpack` and
`RaceStarts.grpack` in `build/`. Use the practice pack from 0.0.11-alfa or
the restored release. With the NMG saves in `games/gta-sa/nmg save`, you can also
build them after compiling GhostRunPack with `python catalogue.py --pack build/V1.grpack`
and `python catalogue.py --side --pack build/SideMissions.grpack`.
Keep personal INIs and room codes out of the build directory.

```bat
python tests/run.py
```

This rebuilds SA and VC, runs the core and game simulations, exercises UDP and TCP
on loopback, and checks both release ZIP variants. For distribution use
`python package.py` or `python package.py --no-pack`.

## Source layout

| Directory | Responsibility |
| --- | --- |
| [core](core/) | Shared C++17 code for Windows plugins |
| [games/gta-common](games/gta-common/) | Vehicle poses, replay interpolation and radar markers |
| [games/gta-sa](games/gta-sa/) | SA hooks, telemetry, missions, save validation, rendering and native menus |
| [games/gta-vc](games/gta-vc/) | VC hooks, telemetry, missions, save validation, rendering and native menus |
| [tools/relay](tools/relay/) | Shared Python relay, room generator and network tests |
| [tools/packager](tools/packager/) | Windows packager UI and SA file discovery |
| [tests](tests/) | Independent core fixture, SA and VC integration tests |

The root Visual Studio projects and release scripts target SA. The current
SA build uses protocol 32 for the NMG and side mission checkpoints. All runners need
the same update to join these rooms. GRPACK1, GRR1 and the existing
relay framing remain compatible.
