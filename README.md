# GhostRun

GhostRun brings synchronized races, live ghosts and split comparisons to
single-player games. **San Andreas 1.0 US** is the first playable integration.
**Vice City** (Japanese executable) is an early alpha.
**Hitman: Blood Money** (Steam) is a working base with [local ghosts](games/hitman-bm/README.md)
only. It is not being developed further.
**Half-Life** (WON, beside Bunnymod XT) is an [early test build](games/half-life/README.md).

[GhostRunSA player guide](games/gta-sa/README.md) | [GhostRunVC player guide](games/gta-vc/README.md) | [0.0.18-alfa release notes](games/gta-sa/RELEASE_NOTES.md) | [Adding a game](core/README.md)

## Download

Each game has its own version number and releases. Update only the games you play.
Everyone in a lobby needs the same build of that game.

| Game | Newest release | Guide |
| --- | --- | --- |
| San Andreas 1.0 US | [0.0.18-alfa](https://github.com/xYamii/GhostRun/releases/tag/0.0.18-alfa) | [GhostRunSA](games/gta-sa/README.md) |
| Half-Life WON | [0.0.2-alfa](https://github.com/xYamii/GhostRun/releases/tag/0.0.2-alfa-hl) | [GhostRunHL](games/half-life/README.md) |
| Vice City, Japanese executable | none yet, build it yourself | [GhostRunVC](games/gta-vc/README.md) |
| Hitman: Blood Money | none, local ghosts only | [GhostRunBM](games/hitman-bm/README.md) |

[All releases](https://github.com/xYamii/GhostRun/releases)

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

For the full suite, copy `V1.grpack`, `SideMissions.grpack` and
`RaceStarts.grpack` from the full 0.0.18-alfa or 0.0.17-alfa ZIP into `build/`.
The [SA guide](games/gta-sa/README.md) also explains how to build all
three packs from the local story, school, side mission and practice saves.
Keep personal INIs and room codes out of the build directory.

```bat
python tests/run.py
```

This rebuilds SA and VC, runs the core and game simulations, exercises UDP and TCP
on loopback, and checks the package contents. Run `python package.py` once
to create the release ZIP with all three save packs.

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
SA build uses protocol 37 with shared Trucking level selection. All runners need
the same update to join these rooms. GRPACK1, GRR1 and the existing
relay framing remain compatible.
