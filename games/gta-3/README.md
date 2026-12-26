# GhostRun III

This first build targets the supplied GTA III PC executable with the 1.1
memory layout. It checks the PE headers, game functions and original calls
before installing any hooks. Other builds stay inactive.

## Play

With GTA III closed, copy `GhostRunIII.asi` and `Practice.gr3pack` from
`build/Release` to the game's `mss` directory. Put any optional settings and
other GTA III packs beside the ASI. Start or load a game and look for
**GHOSTRUN III   F6** in the upper left.

| Key | Action |
| --- | --- |
| F6 | Open or close the in-game menu |
| Up / Down, Enter | Select and activate a row |
| Left / Right | Change the practice save on the third row |
| F9 | Ready, unready or cancel your countdown |
| F10 | Start a solo race or start as host when everyone is ready |
| F11 | Finish manually |

For a solo test, press F10 and wait for GO. The next mission that the game
registers as passed finishes the race. Loading a later save does not count
as a mission pass. Use F11 for a different finish point. Choose **Stop race**
in F6 to clear the race before starting another.

**Record ghost** keeps a take in memory. Stop it through F6, return to your
starting point and choose **Play last take**. Recording again replaces it.
The plugin samples at up to 20 Hz and interpolates between poses. The amber
ghost is your recording. Blue ghosts are other runners. Their shapes show
position and orientation using simplified bodies and vehicles. They do not
interact with the world and can be visible through scenery.

## Practice saves

The third F6 row shows the selected save. Press Enter to reuse an identical
save or fill the highest empty slot, starting at 8. The HUD tells you which
slot to load through GTA III's own pause menu. **Existing slots are never
overwritten.** If all eight are occupied and no save matches, preparation
stops. The source collection stays untouched.

Build packs from the supplied directory in a Visual Studio x86 prompt at
the repository root.

```bat
python tools/packager/iii_pack.py "path\to\GTA3 User Files\Saves" build\Release
python tests/run.py --iii --iii-exe "path\to\gta3.exe" --iii-packs build\Release
```

- `Practice.gr3pack` contains 32 regular starts followed by 14 **NR** variants
  from the `no rockets` folder. The supplied main.scm uses this layout.
- `Toughened.gr3pack` contains 28 starts. It appears only with a script that
  has the Toughened global variable size. Use it with the matching mod.
  A size match alone cannot identify every script modification.

The pack uses the shared index and SHA-256 checks with a GTA III-specific
`GR3PAK1` signature. Its 198 KiB records have zero padding. Only the original
save bytes, including the native checksum, go to disk.

## Rooms

Load the same starting save on each PC before connecting. The host chooses
**Create room** in F6 and sends the copied code privately. Guests copy the
code and choose **Join copied room code**. Everyone presses F9, then the
host presses F10. The countdown holds gameplay until GO. The timer uses
real time, including pauses. Long loads or staying in the pause menu can
interrupt the connection.

LAN rooms use automatic address detection by default. For a nickname or a
relay, create `GhostRunIII.ini` beside the plugin. Replace the example relay
with your server or omit the Host section for LAN play.

```ini
[Player]
Name=Runner
[Host]
Relay=relay.example.com:29570
```

Keep `GhostRunLAN.ini` and `GhostRunRoomCode.txt` private. The GTA III
protocol byte is 130. The room checks script layout but does not transfer
saves, enforce identical starting positions or select a specific mission.
Native title and pause pages, multi-mission routes, full model rendering
and persistent replay files remain future work.

## Reference

The target executable is 2,379,776 bytes with timestamp `0x504D6947` and
SHA-256 `104B86E173997FAB3F45B3D1B523FCC7F2920ABEDC88B8BE5BF112E6F80984B5`.
The executable test reads it without launching the game. For implementation
details see [re3](https://github.com/Jai-JAP/re-GTA/tree/d0e4e15c815afe1033b3322aac492e28c72ab5b8/src)
and the [GTA III plugin SDK](https://github.com/DK22Pac/plugin-sdk/tree/master/plugin_III/game_III).
Neither reference repository is required to build GhostRun III.
