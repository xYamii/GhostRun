# GhostRunSA

Race with up to eight players in GTA San Andreas 1.0 US. Each runner plays
their own game and sees the others as collisionless ghosts. Record runs
offline, race on a LAN or use a relay to play with friends over the Internet.

The release version and build ID appear at the lower left of GTA's main
and pause menus and at the top right of GhostRun pages. Compare
the ID with the ZIP name or the first line of `INSTALL.txt` to check that
everyone has the same build.

## Shoutouts

- **Adsharega** fixed the N.O.E., school, race and challenge saves and helped test the mod.
- **azekif** shared useful GTA resources and helped test the mod.
- **Krzywy** helped shape the original idea for how GhostRun should work and tested it.
- A big shoutout to everyone in the **GTA SPIDRUN POLSKA** Discord!

## Nickname and relay

Choose **GhostRun > Player settings** on the title screen, in a lobby
or from the pause menu. Select a field, type or paste with Ctrl+V, and
press Enter to save. Esc cancels an edit.

- **Nickname** accepts 1 to 12 printable ASCII characters without
  parentheses. Other players see the new name in your current lobby.
- **Relay** accepts a hostname or IP address and a port from 1024 to
  65535, for example `relay.example.com:29571` or `[::1]:29571`.
  Use your server's actual address. The next lobby search or creation
  uses this relay by default. Your current session stays connected.
- To return to LAN, select **Relay**, press Backspace and then Enter.

GhostRun stores each saved field in `GhostRunSA.ini` beside the plugin,
creating the file if needed. Other settings and private invites stay intact.

## Lobby browser

On the GTA title screen, select **GhostRun** in the bottom-right corner
or press F4. GTA draws the entry and the GhostRun submenus. F4 also works
when another mod occupies the fourth slot but the submenu hooks are available.
The same actions are available from **Esc > GhostRun** in gameplay.

Hover to highlight a row and click to select it. Right-click or press Esc
to go back. Click the arrows beside a setting to change it. Use the wheel
to change pages in long lists or move between rows in short menus.
Keyboard navigation still works. Use the arrow keys to move around the
lobby and Enter to select. If another mod owns GTA's menu drawing call,
GhostRun keeps the previous single-column layout and keyboard controls.

1. Choose **Create lobby**. Select **Name**, type a name such as
   **ALL MISSIONS RUN**, and press Enter. Ctrl+V pastes and Esc cancels an
   edit. Names accept up to 24 printable ASCII characters excluding % and ~.
2. Select **Password** for a friends-only lobby. Enter up to 32 printable
   ASCII characters. Leave it empty to let anyone on this network join.
   Names, player counts and the lock icon are visible in both cases.
3. Choose **Network** and select **Create lobby**. LAN works with other
   PCs on the same broadcast network. For Relay, all players need the
   same relay address in **Player settings** and the server needs the updated
   [relay.py](../../tools/relay/relay.py). The browser defaults to Relay
   when an address is configured. Otherwise it defaults to LAN.
4. Guests choose **Browse lobbies**, select the same network and choose a
   lobby. The count includes the host, even in Host only mode. Use
   **Refresh** to update counts. Use the wheel or the **Page** arrows to
   move through results.
   For a locked lobby enter the password, then choose **Join lobby**.
   Only join a host you trust. Shared saves and replays download automatically.

Listed sessions keep their credentials in memory. Joining a listed lobby
does not overwrite a saved private room. To return to a listed lobby,
browse again. Open **Private rooms** for **Create private room** and **Join with code** to keep a
room out of the list. Never share a room code publicly.

The lobby shows all eight seats as players join. A green check marks
ready runners. **To host** shows a recent round trip in milliseconds,
including game processing time. A dash means the host or no recent sample.
Open **Players** for details. Use **Ready** or **Unready** to change your
vote. Votes reset when the host changes the setup.

### Starting solo

Create a room and keep **Role → Host and runner**. With no guests, the
title lobby shows **Start solo** as the first action. Choose a segment, share
its save, then select **Start solo** or press **F10**. GTA loads slot 8
automatically. After GhostRun verifies the save and the fade clears, the
three-second countdown starts. A changed or protected slot blocks the start.

Without a segment, **Start solo** opens GTA's Start Game page. Pick a game,
then press **F10** in gameplay. A lone host can also press **F10** after
manually loading a prepared segment. Solo runs skip the F9 vote. If a
guest joins before GO, use the multiplayer ready check. **Host only**
requires at least one guest.

### Hosting without racing

After creating a room, select **Role** to switch from **Host and runner**
to **Host only**. During gameplay use **Esc > GhostRun > Lobby options > Role**. The host
keeps P1 and can start one to seven guests. Only runners count toward
readiness and results. The host sends no ghost or radar marker.

For [New Game routes](#new-game-routes), choose **Share route**. Only runners start a new game.
For save-based segments, follow these steps.

1. Choose **Segment setup** and **Share save** as usual. Sharing still
   prepares the host's slot 8. The host can stay in the lobby without
   loading it or pressing F9.
2. Guests wait for the save to sync, then choose **Ready** in the lobby
   or press **F9** in gameplay.
3. Choose **Start race** or press **F10**. Only runners load the save.
   Check finish times under **Players**. Keep GTA open as host.
   Reconnecting restores **Host and runner**.

### Sharing a segment

**Only join trusted rooms.** Joining allows automatic download of files
published through the title lobby. A checksum checks the transfer. It
cannot establish that a stranger's save is safe to load.

For [New Game routes](#new-game-routes), choose **Share route** and skip the save steps.
For a [custom pack](#custom-save-and-replay-packs), choose **Share pack entry**.
The following steps cover the built-in checkpoints and personal slots.

1. As host, open **Segment setup**. Choose a built-in checkpoint
   or a personal save in slots 1–7. Choose the route, start and goal.
   Left and Right change values. Hold Shift for larger steps. Use
   **More settings** to edit mission splits and **Starting conditions**
   for health, armour and weapons. On weapon rows Ctrl adjusts ammo by
   one, Shift by ten and both by a hundred.
2. Select **Share save**. Every built-in start includes the
   [F3 replay for that checkpoint](#practice-segments). You can also select
   a GhostRun recording on the **Ghost** row. For **personal slots** the plugin
   reads `Documents\GTA San Andreas User Files\replay.rep` on each share.
   A missing file allows save-only sharing. A locked or invalid file stops it.
3. Everyone, including late arrivals, receives the same snapshot automatically.
   Guests can check **View segment**. If the transfer fails, correct the
   issue and choose **Retry download**. During a run, late arrivals download
   immediately and wait for the race to end before activating the save.
4. The plugin verifies the files before preparing slot 8. It protects
   unrelated saves and keeps a copy of each replaced practice save beside
   slot 8 as `GTASAsf8.b.<hash>.grbak`. The guest's GTA replay is backed
   up as `replay.rep.<hash>.grbak` before replacement. If the host has no
   replay, the guest's existing file stays in place. Use GTA's F3 to play
   the native replay. Only use files from hosts you trust. Header, size
   and transfer checks cannot guarantee a replay is safe to play.
5. Once synced, guests choose **Ready** to allow the host to start the
   segment. The host chooses **Start race** or presses **F10**. Runners
   load slot 8 automatically and wait for each other. The shared reference
   follows the clock from GO. **Back to main menu** keeps the room connected.
   **Leave lobby** disconnects.

### Restarting, stopping and finishing

- **Reset race** reloads the same segment for the current runners and
  starts another countdown. Guests do not need to vote again.
- **Stop race** cancels a start or ends a race and releases everyone to
  free roam. Your menu stays open and the selected segment stays available.
- When the race finishes, **Segment setup** unlocks automatically. The
  last results remain available. Choose the next segment and share it.
- After a failed mission, load the same slot 8 to retry. GhostRun checks
  the save contents. Time spent loading counts and completed splits stay
  recorded. A different save or New Game moves you to WATCH.

## Quick start

1. Use the same **Protocol 37** build on every PC. Close GTA, extract the
   ZIP and follow `INSTALL.txt`. You need an ASI loader. The release ZIP includes
   `V1.grpack` with 85 story starts and four school saves, `SideMissions.grpack` with 13 optional missions and
   `RaceStarts.grpack` with seven practice starts.
2. Start GTA, set your nickname in **GhostRun > Player settings** and load a save.
   Open **Esc > GhostRun** in gameplay. Try **Demo room** on a fresh install, or have
   one player choose **Create lobby**. Guests choose **Browse lobbies**.
   For Internet browsing, everyone should
   [configure the same relay](#rooms-from-inside-the-game-no-python) first.
3. The host chooses **Segment setup** and shares a start. Guests receive
   the selected save and any included replay automatically. Only accept saves from
   trusted hosts. If slot 8 is protected, back up your own save before
   making that slot available.
4. Guests press **F9** when synced. The host presses **F10** to load
   the segment for everyone racing. Wait for the centered **3, 2, 1, GO!**
   before entering the first mission.

The Win32 plugin checks the US signature and expected Render2dStuff call
before installing its game-thread callback. A conflicting hook at that
call site disables the plugin. Networking starts from the title lobby or pause menu.

## Controls

During gameplay press **Esc** and choose **GhostRun** just above **Quit Game**.
The first page shows the race controls for your role. Hosts can start,
reset or stop a race. Guests can ready up once synced and review the
segment. Select **Players** for the full roster. **Lobby options** has
role, private invitations and Leave lobby. **Ghost and display** has
replay export, HUD, Details and **Ghost opacity**. Press Left or Right to
adjust other runners and their name tags in 10% steps. The default 100%
keeps the usual translucent look. At 0% only the radar arrows remain.
To see changes as you make them, press **F6** in game and choose **Adjust HUD
and ghost**. The live HUD stays on screen while you change it with the
arrow keys. Backspace closes and saves. Movement is blocked while it is open,
and the race clock keeps running.

**My ghost** in the same panel picks the character other runners see instead of
CJ, such as Big Smoke, Sweet or Tenpenny. It follows your own movements. GhostRun
reads the shape from each viewer's `models\gta3.img`, so ghosts stay
untextured and your own character does not change. Viewers without that model see CJ.

**My ghost colour** sets your ghost, name tag and radar arrow. Choose one of
36 hues, then adjust **Saturation** and **Brightness**. Both are also under
**Player settings**, on the title screen and in a lobby. A still copy of your character beside you shows
the result. **Auto** uses the colour of your seat in the room. Your own
replay takes the chosen colour too. Two runners may pick the same colour.

Your replay and the shared reference keep their original opacity. The
setting is saved locally as `GhostOpacity` under `[Display]` in `GhostRunSA.ini`.

The same menu controls the live clock, details and standings. Set **HUD size**
from 50% to 200% in 10% steps, **HUD opacity** from 20% to 100%, **Background** from
0% to 100% and **HUD position** to any corner. Size is relative to the
screen resolution and defaults to 100%. At small sizes, padding shrinks
faster than text and long names shorten to leave room for progress and times. GhostRun
fits the panel to the screen and saves your choices locally. Menus, countdown and results
keep their own layout.

In windowed mode the HUD and F6 menu compensate for differences between
the game's aspect ratio and the window's client area. With DxWnd active,
`GhostRunSA-display.log` beside the plugin reports the latest render size,
client size and correction factors. Matching the in-game resolution to the
window gives the sharpest text.

The race clock, splits and results switch from minutes to hours at
1:00:00.000. For example, 61 minutes appears as 1:01:00.000.

### Finding a mission

In **Segment setup** or **Practice segment**, choose **Start** or
**Finish**. Select **Search**, type a mission name or number, then
click a match directly. With the keyboard, press Enter to browse
matches and Enter again to select. Scroll or use Left and Right to
change pages. Esc cancels an edit or goes back. Choosing a start
after the finish also moves the finish forward and vice versa.

**More settings** groups split order, starting conditions and the
title menu's reference ghost. If custom splits control the finish,
choose **Use story order** or **Use DLC order** in the split editor to restore range selection.
Side activities keep their **Save** and **Goal** controls.

**F6** opens a quick menu during gameplay. The orange row shows the
current selection. Click a row or use Up, Down and Enter. Use it for ready and start,
manual finish, reset, stop, results, recording, playback and HUD visibility.
The game keeps running while the quick menu is open. If a mod occupies
the pause entry or a required menu hook is unavailable, F6 opens the
full in-game menu. F4 only opens GhostRun on the title screen.
GTA keeps its native F3 replay control.

| Key | Action |
| --- | --- |
| Esc | Open GTA's pause menu, or go back one page |
| F6 | Open or close the quick menu, or close the results table |
| Hold F7 | Scroll or press Up / Down to change pages. Choose with the mouse or Left / Right. Release F7 to play or press Backspace to cancel |
| Up / Down | Select a row |
| Enter | Choose the selected row |
| Left / Right | Change a value. Hold Shift for larger steps |
| Backspace | Go back in the F6 menu |
| F9 | Ready or unready during gameplay |
| F10 | Start solo, or start a multiplayer countdown when all runners are ready |

The wheel remembers your last page. All 36 gestures use built-in GTA animations.
**Gestures** keeps the original six. **Casual** adds phone gestures, a
scratch and more. **Reactions** includes a dodge, cowering and flinching.
**Memes**, **Finish** and **Party** add laughs, celebrations and dances. Their
animations load from your game on first use, so the first try can take a moment.
Dances and a few others repeat until you press F7 or pick another gesture.
**NSFW emotes** in Player settings is **Hidden** by default. Other ghosts then
disappear while they play a gesture marked `Nsfw`, and those gestures leave
your own wheel.
These are visual effects only. Try them on foot in free roam
or after your finish, once the game gives you control outside a mission.
The wheel closes during a load, a countdown or a native replay.

Pausing before GO withdraws a gameplay vote. Once the segment has synced,
guests can select **Esc > GhostRun > Ready** without returning to free roam.
Sharing another segment clears the vote. A verified start position stays held while the pause
menu is responsive. Opening the pause menu after GO keeps the clock running.

When you finish a race a banner shows your time and place. Other
runners' finishes appear as short notices at the top. When every
runner has finished or dropped out, a results table shows place, time
and gap to the winner. A finish your PC received stays on the board if
the runner leaves. A runner can appear offline after two seconds without
updates. GhostRun waits up to 30 seconds from their last update before
counting a lost connection as DNF. Withdrawing from the run takes effect
immediately. Mission tracking continues during full camera fades.
The table closes after 10 seconds or when you press F6. **Show results**
opens it again until you close it, start another run or reconnect.
GhostRun keeps the room connection alive while GTA is in the background
as long as the game continues to process Windows messages.

If GTA accepts a built-in cheat code after the segment loads and before
you finish, you get a DNF. Other runners keep racing. Reloading the save
during that run keeps the DNF. In a tournament this applies to the current
leg. Cheat counts already in the save and codes entered in free roam
do not count against a new run. All players need the updated ASI.

## Ghosts and rooms

When a runner controls an RC vehicle, their ghost and radar marker follow
the RC model. They switch back to CJ when remote control ends.

With no GhostRunLAN.ini beside the ASI, Esc > GhostRun > Private rooms > Demo room starts a private
one-PC test on 127.0.0.1. Walk or drive and
look four world units east for P2. Both players use real encrypted UDP
sockets. Esc > GhostRun > Lobby options > Leave lobby disconnects. F6 > HUD hides tags and the HUD;
Details toggles debug details.

Other players in the same interior show as small coloured arrows on the
radar and the pause-menu map, pointing where they face, one colour per
slot (P1 yellow, P2 blue, P3 red, P4 green, P5 purple, P6 orange, P7
cyan, P8 pink). Players beyond the radar's range sit on its edge. Turning
off the GhostRun HUD leaves the player arrows visible on GTA's radar and map.
The full map keeps receiving positions while open. Each player's model and
name tag use the same colour as their arrow.

Shops and restaurants that share one interior (every Burger Shot, every
24/7 of a kind) keep their runners apart: each runner also sends the
entrance they came in through, as GTA records it for saves, and a ghost
shows only to runners who used the same entrance. After a mission
teleports CJ inside, the entrance is unknown and only the interior
number is compared. Local ghost recordings still compare the interior
number only.

Remote players' cars use the real model. If no car of that model is near
you, the plugin loads the model in the background, as GTA does for
traffic, and copies its shape. A plain box shows only for a moment while
it loads.

### Rooms from inside the game (no Python)

Use [Player settings](#nickname-and-relay) for your name and relay.
For manual configuration and advanced LAN options, the corresponding
`GhostRunSA.ini` beside the ASI looks like this.

```ini
[Player]
Name=Kacper

[Host]
; For browsing, set this on every PC using the same updated relay.
Relay=relay.example.com:29571
; LAN room instead: leave Relay out. Address defaults to this PC's LAN IP.
;Address=192.168.1.25
;Port=29570
```

Names are 1 to 12 ASCII characters without parentheses. Everyone sees
the name each player chose. Equal names get a number in slot order,
for example Jeff and Jeff(2). Names only label the HUD.

For LAN browsing, allow the host to receive UDP 29572 for discovery and
UDP 29570 (or the configured port) for gameplay on the private network.
Discovery broadcasts do not cross a VirtualBox NAT boundary. Use a bridged
adapter or browse through the same relay. A host that vanishes can stay
listed on the relay for up to 12 seconds. Refresh to see the current list.

### Private rooms with codes

1. In gameplay the host chooses **Esc > GhostRun > Private rooms > Create private room**. A new room replaces your previous one. The plugin
   creates a new room, saves your GhostRunLAN.ini and
   GhostRunRoomCode.txt, copies the room code (`GR2-…`) to the clipboard
   and starts hosting. **Copy room code** copies it again later.
2. Paste the room code to your friends, for example in a private group
   chat. Everyone with the code can join, so treat it like a password.
3. **Guest:** copy the room code, go into gameplay while disconnected,
   open **Esc > GhostRun > Private rooms** and choose **Join with code**. The host (or the
   relay) gives you the next free seat; the HUD shows JOINING ROOM until
   then. Up to seven guests.

The host needs no router port forwarding: Internet rooms only make
outgoing connections to the relay. Creating a new room replaces your
GhostRunLAN.ini, and the old code stops working. room.py still makes
per-seat INIs when you want each guest to hold only their own key.
Relay names are looked up in the background while connecting; the HUD
shows CONNECTING... and Esc > GhostRun > Cancel connecting stops a slow lookup.
**Reconnect to last room** uses the room you last created or joined.

Packets older or newer than 10 s are refused, so all PCs need roughly
correct Windows clocks. If a guest cannot connect or a runner disappears,
check the time on both PCs. A rejected packet no longer triggers a popup
or blocks readiness for the whole room. LAN rooms pick the address of the
adapter with a default gateway, so VirtualBox/VPN host-only adapters are
skipped; set `[Host] Address=` to override. The host's firewall must
allow inbound UDP on the LAN port; Internet rooms need no inbound rule.

### Rooms with room.py

For two to eight PCs on one private IPv4 LAN, the host can also run this
example from the repository, substituting their own LAN address and
total players.

```powershell
python tools/relay/room.py 192.168.1.25 --players 4 --names Jeff,Kacper,Sam,Alex
```

`--names` is optional. List one name per player, host first, each 1 to
12 ASCII characters without `; = [ ] ( )`. Every INI gets the same
roster, shown on the standings, status line and ghost tags. A name a
player sets in GhostRunSA.ini takes priority. Without either, players
show as P1 to P8.

1. Install the same **protocol 37** GhostRunSA.asi on every PC. Older
   builds will not appear in the room. Existing room INIs still work.
   The generator prints a fresh folder inside rooms. Keep the host
   folder private. Copy its GhostRunLAN.ini beside the host ASI.
2. Give each guest only their own guest-N/GhostRunLAN.ini in private.
   Each guest puts that file beside their ASI. Slot 0 displays as P1,
   guest-1 as P2 and so on. Never share the whole room folder.
3. Load into gameplay, then choose Esc > GhostRun > Private rooms > Reconnect to last room on each PC. The host listens on
   the chosen address at UDP 29570 by default. Change it with --port.
   Keep the PCs' clocks within ten seconds of one another. The host
   must keep GTA running. Leaving or losing focus
   for two seconds can cause a runner to disappear until updates resume.
4. Check the online count. Runners appear within 300 m in the
   same area. Try vehicle entry, F1 playback, leaving and rejoining.
   Esc > GhostRun > Lobby options > Leave lobby leaves. Rename or move the INI while disconnected to use the demo.

Use a fresh room for each group. Configuration files contain bearer keys.
Each guest has a distinct AES-256-GCM key shared with the host. The host
validates and relays snapshots. Participants can misrepresent their own
state and the host controls relayed data. Freshness uses timestamps with
a ten-second window and a per-runner high-water mark that survives
reconnects until GTA closes. Restarting GTA clears that history.
The cheat check relies on each player's game reporting its own counter.
It cannot detect external trainers or a modified client. Never port-forward the
host's UDP port. For players on different networks use the relay below.

## Internet rooms through a relay (prototype)

`relay.py` is a small UDP forwarder for a Linux VPS. Players connect out
to it, so nobody needs port forwarding and players only see the relay's
address, not each other's. Open lobbies publish guest credentials to everyone browsing,
including the relay. Password-protected lobbies publish encrypted guest
credentials. Use a strong, unique lobby password. Private rooms exchange
guest credentials separately. Game traffic uses AES-256-GCM.

1. On the VPS (Python 3.8+, no packages), open UDP and TCP 29571 and run
   `python3 tools/relay/relay.py --port 29571`, or install `deploy/ghostrun-relay.service`
   as described in that file. It prints a status line every minute. By
   default it listens on `::`, which serves IPv6 and IPv4 clients together.
   Use `--bind 0.0.0.0` for IPv4 only.

   **TCP fallback.** The relay also accepts TCP on the same port. A player
   whose UDP gets no answer within three seconds switches to TCP by
   itself; the HUD status shows `TCP`. This helps behind providers that
   forward only TCP ports (for example a shared IPv4 address with a few
   TCP ports for an IPv6-only VPS). TCP can stutter on a lossy line, so
   UDP stays first. Force a choice with `RelayTransport=tcp` or `udp` under
   `[Player]` in GhostRunSA.ini. `--no-tcp` serves UDP only. If the HUD
   shows `NO RELAY`, neither transport reached the relay.
2. For browsing, everyone sets the same relay address. Private rooms only
   require this on the host. Set **Player settings > Relay** before creating
   the room, or generate it with room.py. Use a DNS name, an IPv4 address,
   or an IPv6 address in brackets:

   ```powershell
   python tools/relay/room.py --relay relay.example.com:29571 --players 4
   python tools/relay/room.py --relay [2001:db8::1]:29571 --players 4 --names Jeff,Kacper,Sam,Alex
   python tools/relay/room.py --relay 203.0.113.5:29571 --players 4
   ```

   Every player must be able to reach that address. An IPv6-only VPS
   (AAAA record only) needs IPv6 at every player's home; check with
   test-ipv6.com. With both A and AAAA records each player connects with
   whatever they have, and one room can mix both, because the relay
   routes by token, not address.

3. Hand out the INIs exactly as for LAN rooms and choose Esc > GhostRun > Private rooms > Reconnect to last room in gameplay.
   The host announces the room to the relay about once a second.

Relay access uses separate 128-bit tokens in the INIs. The room ID commits
to the host's token, so only the host can open the room, and the host's
announcement registers a digest of each guest's token. With a room code
all seats share one guest token, and the relay gives each joiner a free
seat. The relay acknowledges hellos and seat requests with an 8-byte reply.
Tokens travel in clear, so a seat moves to a new address only after its
old address was silent for 5 seconds: a copied packet cannot take over an
active player. A host or guest reconnecting from a new port may wait up to
5 seconds for that reason. A guest can only
use their own slot and can only reach the host. Guest tokens are stripped
before forwarding. Rooms are forgotten after ten idle minutes. Each slot
is limited to 1,000 packets a second, enough for save transfers.

Limits: one relay instance, and
the relay operator can see player IP addresses and traffic timing.
PC clocks must still agree within ten seconds. Treat it as a trusted-group
prototype: the relay is not hardened against large floods. Run
`python tools/relay/test_relay.py` for unit tests and, after building
`build/RelayTests.exe`, `python tools/relay/relay_e2e.py` for a loopback end-to-end
test that routes plugin sessions through a real relay.

Position, orientation, area, vehicle entry and compressed CJ transforms
are sent at up to 20 Hz. Title lobby publications download automatically.
Pause menu personal save sharing also includes the current replay.rep automatically.
Geometry stays local. A matching
local vehicle or CJ mesh must be available, otherwise an outline is used.
The LAN renderer keeps its own mesh cache, separate from ghost recordings.

## Practice segments

Place the packs you want to use beside `GhostRunSA.asi` on the host or
offline PC. The plugin checks every save and replay in the selected pack
against its built-in SHA-256 digests before writing to slot 8.

In **Segment setup**, select **Route** and press **Right** once from
**Story** to choose **DLC Missions**. The built-in **Save** row changes
from **V1 +REP** to **DLC +REP** and the start defaults to Air Raid.

Open **Start** or **Finish** to search by mission name or number.
**Story** lists missions 1 through 86. **DLC Missions** lists only
87 through 99. Switching routes resets the range to a single mission.
Choose a later **Finish** to time several missions.

For **001 Big Smoke**, choose **Story > Start > 001 Big Smoke** in a lobby.
**Finish** defaults to Big Smoke. Choose a later mission to keep timing
after Big Smoke. Select **Share route**, then **Start solo** or start the
multiplayer race. GTA starts a New Game on each runner's PC. The opening
counts from GO. This start uses the default mission order and loadout
and leaves slot 8 and the F3 replay untouched.

| Pack | Checkpoints | Missions |
| --- | --- | --- |
| `V1.grpack` | 002 through 086 | Ryder through End of the Line Part 3 |
| `V1.grpack` | Races and schools | Driving, Bike, Boat and Flight School |
| `SideMissions.grpack` | 087 through 089 | Zero, from Air Raid to New Model Army |
| `SideMissions.grpack` | 090 through 093 | Cesar, from Zeroing In to Puncture Wounds |
| `SideMissions.grpack` | 094 through 099 | Heist, from Architectural Espionage to Breaking the Bank at Caligula's |

| Start checkpoint (inclusive) | F3 replay |
| --- | --- |
| 002 Ryder through 007 OG Loc | Big Smoke |
| 008 Life's a Beach | OG Loc |
| 009 Running Dog through 028 Badlands | Life's a Beach |
| 029 Tanker Commander through 035 Farewell My Love | Badlands |
| 036 Are You Going to San Fierro through 099 Breaking the Bank at Caligula's | Farewell My Love |

**+REP** on the Save row means the start includes an F3 replay.
GhostRun installs it when preparing the start. Reaching a later split
leaves that file in place. Sharing a new start selects its replay afresh.

1. Open **Esc > GhostRun > Segment setup** or **Practice segment** offline. Offline players and hosts
   can edit the route, first checkpoint and finish. Up/Down selects a row,
   Left/Right changes it and Shift jumps ten entries.
2. Select **Share segment** as host or **Prepare slot 8** offline. Guests automatically receive the selected save and
   any included replay. Sharing clears readiness. Back discards unapplied changes.
3. GhostRunSA creates slot 8 if empty. It replaces only a known built-in
   checkpoint, an exact match for a recognized RaceStarts save, or an
   unchanged custom copy it previously prepared.
   Unknown or modified saves are protected.
   For a timed run, join the room before loading. Starting the segment
   loads slot 8 automatically. A save title can be the previous mission,
   for example Big Smoke for Ryder. GhostRunSA checks the slot name and
   the SHA-256 of the bytes from GTA's open save stream.
4. Online, movement is blocked while the load fades in. GTA's clock and
   scripts run until the view clears, then gameplay freezes until GO.
   **Stop race** or leaving the room releases the hold. Offline practice
   and races without a selected checkpoint allow movement before countdown.
   Enter mission markers normally. Every main checkpoint ends on an
   automatic split. **F6 > Finish now** is available for race goals.

If the fade never clears within 15 seconds or the grid loses visible
gameplay for three seconds, the plugin releases controls and clears
readiness. Check the save and start again. During a race, normal deaths
and mission retries keep the timer running, including a verified reload
of the same slot 8.

## Custom save and replay packs

You can use your own `.grpack` files alongside V1 or on their own.
The names `V1.grpack` and `SideMissions.grpack` are reserved for the built-in catalogues.

1. Make a folder containing a copy of each GTA save you want to share.
   Give optional replays the same base name as their save. For example,
   `Ryder.b`, `Ryder.rep`, `Ryder.grr` and `Big Smoke.b` make two entries.
   The second entry contains just a save. Alternatively, make one subfolder
   per mission. With one save in a folder, the tool pairs it with the single
   `.rep` and/or `.grr` there regardless of name, so you can keep
   `GTASAsf1.b` and `replay.rep`. Only the folder and its direct subfolders
   are scanned. Use up to 256 saves per pack.
2. Drag the folder onto **GhostRunPack.exe** (a separate download on the release page), or double-click
   the tool and choose a folder. Check the preview and pick a new filename.
   The tool verifies each entry after writing. Drop an existing pack onto
   the tool to check it again. The tool runs independently of GTA.
3. Place the pack beside `GhostRunSA.asi`. Reopen **Segment setup** in
   the title lobby or **Esc > GhostRun** to refresh the list (up to 64 packs).
   On **Save**, press **Left** from **V1**. Keep pressing Left
   to advance, or hold Shift for larger steps. Set the route, start and
   finish yourself. A filename does not select missions.
4. Choose **Share pack entry** as host or **Apply pack entry to slot 8**
   offline. Offline practice requires a manual load. Guests receive only the selected
   save and its attachments. They do not need the pack.

**+REP** is a GTA F3 replay. Applying it on the host or a runner replaces
`replay.rep` after backing up an existing different file as
`replay.rep.<hash>.grbak`. **+GRR** is a GhostRun reference ghost for
the room at GO. Missing attachments stay absent. The plugin never adds
your personal replay or a previously selected reference to a pack entry.
Without +REP, F3 still uses your existing local file. Only load trusted files.

For automated builds, use the same tool from the command line.

```bat
GhostRunPack.exe --build "My saves" "My route.grpack"
GhostRunPack.exe --check "My route.grpack"
```

### RaceStarts practice pack

Copy the updated `RaceStarts.grpack` from the release ZIP next to `GhostRunSA.asi`.
Starting from V1, choose a race, challenge, courier route or Trucking. The **Save**
row follows the goal. Choose **Share pack entry** or **Share segment**.
Only the host needs the pack. Personal slots and custom packs keep their
own starting positions. To browse packs manually, press Left from V1.

- **Street and air** unlocks all four tournament markers. Choose a named
  street or air race under **Races and schools** and start the run.
  GhostRun moves CJ to the venue and selects the course. The shared
  countdown waits for every runner to reach the starting grid. **Any race
  win** starts at the Los Santos marker and leaves the course choice to you.
- **LS Courier**, **SF Courier** and **LV Courier** each select their own
  save. CJ keeps the saved position near the shop vehicle at GO. Choose
  1 to 4 runs under **Goal**. Each return to the selected shop counts.
- **Stadium** and **Trucking** share the unlocked race save.
  GhostRun moves CJ to the event marker at GO.
  For 8-Track and Dirt Track, it raises driving or motorcycle skill
  to 20% if needed. The LV stadium weekday selects Dirt Track or Kickstart.
  These adjustments apply in memory to this practice start only.
- With **RaceStarts / Trucking**, select **First level** (1 to 8).
  **Goal** sets the number of consecutive deliveries. Level 8 is the last one.
  For instance, start at 6 with a goal of 3 to run levels 6, 7 and 8.
  During a race, step out of the truck after each successful delivery
  to return to the marker for the next one. The final split ends the run.
  Loading slot 8 during a race restores the current level.
- **Chiliad Challenge** starts near the summit bike with full
  cycling skill and no downhill wins.
- **BMX Challenge** starts beside the Glen Park skate park BMX with
  full cycling skill.
- **NRG-500 Challenge** starts by the motorcycle at the Easter Basin
  dry dock with full motorcycle skill. Both BMX and NRG-500 reset the
  follow camera when the practice save becomes playable.

For the three bike entries, select **Route > Challenges** and set **Goal**.
Use **Chiliad (custom)**
to choose the downhill courses.

## Use your own starting save

Save normally in **slot 1–7** on the host. Pick a save with the desired
mission or activity available. A custom start works without the V1 pack.
The plugin leaves the source alone and uses slot 8 for practice.

1. For a timed run, join or create the room first. Open **Esc > GhostRun >
   Segment setup**. On the **Save** row, choose a slot number. Choose a Route and Goal
   or the first and last story missions. These mission numbers tell the
   timer what to expect. They do not unlock missions or change the spawn.
2. The host presses Enter on **Share segment** to
   prepare slot 8 and offer a snapshot to the room. Offline practice
   prepares slot 8 without sharing. A new connection clears custom
   selections. Reapply to share a newer version. After joining or leaving
   a room the HUD shows **Custom save cleared** and F9 stays blocked until
   you share it again. Leave and rejoin to race
   without a checkpoint instead.
3. Each guest receives the save and any included replay.rep automatically.
   The one-PC demo mirrors P1 and skips the download.
4. Wait for sync. Guests choose **Ready** or press F9 in gameplay.
   P1 presses F10 to load slot 8 and start the countdown.
   Enter the mission or start the activity after GO.

Use trusted rooms and compatible saves only. Anyone with a valid guest
key can request the offered snapshot while the lobby is open. It includes
the entire saved game. Only share a file you're comfortable giving them.
The plugin checks the 202,752-byte size, BLOCK signature, game checksum
and SHA-256, including the bytes GTA reads. These checks detect corruption
and mismatches. They cannot establish that a host's save is safe to load.
The local `GTASAsf8.b.grstamp` records the last prepared custom digest.
Replacing slot 8 yourself can cause the next preparation to be blocked.

## Pick individual story splits

Open **Esc > GhostRun > Segment setup**, choose **Story** or **DLC Missions**
under **Route** and pick the starting save. Open **More settings** and
select **Story splits** or **DLC splits** to see the current timed missions. Guests can browse the host's list. The host or
an offline player can edit it before a race.

- Use Left/Right on **Split** to select a position and on **Mission** to
  change the mission. Hold Shift to step by ten.
- Choose **Move earlier**, **Move later**, **Insert split** or **Remove
  split** to edit the list. **Use story order** or **Use DLC order** restores the original range.
- Choose **Done** to return to setup, then apply or share the save.

The first edit creates a custom list. Its last split becomes the automatic
finish. Leaving setup before applying discards edits. Changing routes clears the draft list.

For example, start with 002 through 005 and remove 003. Ryder, Cleaning
the Hood and Drive-thru now get timed splits. You still play Tagging up
Turf if GTA requires it, and that time stays on the clock. The editor
cannot unlock missions or verify every prerequisite in a save. It warns
about earlier checkpoints and changed order. If a later pass appears
early, the standings flag it and keep waiting for the expected mission.
Reset and reload if that pass can no longer be earned in order.

The host sends the ordered list with the setup. Applying a changed order
clears readiness and requires a fresh sync before starting.

## Side activities

### New Game routes

In a solo or multiplayer lobby, open **Segment setup** and choose a **Route**.
The host can change **Goal** with the arrows before choosing **Share route**.
Hold **Shift** to change the goal by 10. The minimum is 1 and each route
defaults to its full target below. Right at the maximum takes you to 1.
Left at 1 returns to the maximum. **Reset** keeps your chosen goal.
**Start** stays on **New Game**. No pack, replay or slot 8 is required.
The host can stay in **Host only** mode while the runners play.

When everyone is ready, start the run. GTA begins a new game on each
runner's PC. The countdown holds the opening before play. The race clock
starts at GO and includes the opening cutscene, travel and retries.
Skipping to CJ's house on Grove Street is fine. GhostRun never waits for a
specific spawn, mission or cutscene ending. **Reset** starts the same
route from a new game. Loading a save manually withdraws you from the run.

| Route | Default finish |
| --- | --- |
| All tags | 100 sprayed tags |
| All snapshots | 50 snapshots |
| All horseshoes | 50 horseshoes |
| All oysters | 50 oysters |
| All collectibles | All four sets above, 250 total |
| 69/70 Unique Stunts | Complete 69 jumps and discover all 70, in either order |
| All hotdogs | One purchase from each of the 20 hotdog vendors |
| Taxi | 50 paid fares |
| Vigilante, Firefighter, Paramedic | Complete level 12 of the selected activity |

**All hotdogs** covers the 14 chilli dog stands and 6 parked hotdog vans
on PC, in any order. Each counts once and costs $1. The clock stops at the
last purchase. Noodle, ice cream and vending machine purchases don't count.
Buy from a van where it is parked.

A shorter collectibles goal counts any mix of the four sets. Shorter
Unique Stunts goals count successful landings alone, including a custom
goal of 69. Select **69 completed, 70 found** for the full category.

On the full route the HUD shows **Landed** out of 69 and **Found** out of 70.
After 69 landings, discovering the last jump finishes the route even if the landing fails.
If you discovered all 70 first, your 69th successful landing finishes the run.

### Save-based activities

Choose **Save** and **Goal**. On the built-in Save row, hold **Shift** and
press **Left / Right** to pick an unlocked checkpoint. Plain arrows
switch between built-in saves, custom packs and personal slots.

| Route | Goal | What counts |
| --- | --- | --- |
| LS, SF or LV Courier | 1 to 4 runs | Completed returns to the selected shop only |
| Trucking | 1–8 deliveries | Successful deliveries since GO |
| Challenges | BMX Challenge | Collect 19 rings in a single attempt at the Glen Park skate park |
| Challenges | NRG-500 Challenge | Collect 18 rings in a single attempt at the Easter Basin dry dock |
| Challenges | Chiliad single course | Win Scotch Bonnet, Birdseye Winder or Cobra Run |
| Challenges | Chiliad (3 wins) | Win Scotch Bonnet, Birdseye Winder and Cobra Run in order |
| Challenges | Chiliad (custom) | Win the host's selection of one to three courses in order |
| Races and schools | Any race win | Any new tournament win with a changed race pass key |
| Races and schools | One event | Cross the finish line or pass the selected event |

With the built-in **Save** selected, choose **Races and schools** and set
**Goal** to a school. The Save row shows the school name. The host needs
the matching `V1.grpack`. Each school has its own save and includes the
Farewell My Love F3 replay. Personal slots and custom packs use their own positions.

| School | Built-in start | Splits |
| --- | --- | ---: |
| Driving | Inside the driving school in Doherty, San Fierro | 12 |
| Bike | Inside the Blackfield school, west of the TV marker | 6 |
| Boat | Inside the Bayside Marina office, with a direct path to the marker | 5 |
| Flight | Verdant Meadows, separate from the story save for Learning to Fly | 10 |

For a school goal, **Challenge** shows the test each runner has selected.
The fraction beside their name counts completed tests. Unlocking the next
test records a split. The last split comes when GTA marks the school as
passed. Choosing a different test, retrying or replaying one you passed
doesn't earn a split. Left and right variants share one split.

For a full set of splits, start with the built-in school save. A custom
save can already have tests unlocked. GhostRun leaves those times blank.

Open **Goal** and select **Search** to find an event by name or number.
Try `school`, `air` or `stadium` to see all events in that group. Click a
result or press Enter to browse, then Enter again to select. You can also
cycle through goals with Left and Right on the **Goal** row.

The list includes **Any race win**, 16 street races, six air races,
8-Track, Dirt Track, Kickstart, Blood Bowl and all four schools.
Named street and air races, 8-Track and Dirt Track count a finish in
any position. Kickstart and Blood Bowl require a win. **Any race win**
still requires a new tournament win.

After a crash or a failed attempt, load the same **slot 8** from the GTA
pause menu. On the RaceStarts save, GhostRun takes CJ back to the marker
and selects the same street or air race. Stadium events return to their
entry marker. A race list resumes at the current leg. The session clock
keeps running and previous finishes stay on the board. You can also get
out of the vehicle after a failure to retry without loading.

With **Any race win**, GhostRun remembers the last tournament course
it saw you start during the run. In offline practice, select a named
race to have it start automatically when you load slot 8.
For an event already won in a personal save, **F6 > Finish now** is
available as a manual fallback.

Activity detection is experimental on the target US game and still needs
in-game testing.

### Bike challenges

Use the same protocol 37 build on all PCs. In **Segment setup**, choose
**Route > Challenges** and set **Goal**. Challenges require a save. Use
the [RaceStarts practice pack](#racestarts-practice-pack) or pick a save
near the bike with the area unlocked, then share the segment.
BMX needs 20% cycling skill.
For Chiliad, use at least 40% cycling skill and get on the mountain bike
at the summit between 07:00 and 18:00 in game.

The usual shared countdown starts after everyone loads. Ride to the bike
and get on after GO. Travel and retries count toward your time. The board
shows rings for the current attempt or distinct Chiliad courses won.
Failing a BMX or NRG-500 attempt clears its rings. A win already in the
save gives no credit. GhostRun checks the last ring on repeat attempts
and the course change on Chiliad wins. The timer stops automatically.

For **Chiliad (custom)** open **Courses** before sharing. All three courses
are selected initially. Use the **Race** row to browse Scotch Bonnet Yellow
Route, Birdseye Winder and Cobra Run. **Race only this** keeps just the
highlighted course. **Move earlier** and **Move later** change the order.
**Remove race** drops a course and **Add to list** restores a missing one.
Changing **Course** to one already listed swaps their positions. Choose
**Done**, then **Share save**. Guests can review the host's order.

Get on the summit bike for each attempt. With the Chiliad practice save,
dismount after a failure or between courses to return to the summit.
GhostRun selects the next course
as the mission starts. A loss leaves the same course next. The clock runs
continuously between races. The course selector changes in the running
game, so use a practice save if you want to keep normal story progression.

## Automatic splits and standings

The fraction beside a name counts completed route steps. A separate column
appears when the game reports progress within the current attempt.

- **CP** counts checkpoints passed in Chiliad and native road, air and
  stadium races. On circuits the total covers every lap.
- **Points** shows progress toward beating the Kickstart record. **Sec**
  compares the Blood Bowl clock in whole seconds to the time to beat.
- **Drops** counts deliveries in the current LS, SF or LV Courier run.
  Return to the shop after the last drop to earn the run split.
- **Saved**, **Fires** and **Targets** count patients delivered, fires
  extinguished and targets cleared on the current service level.

A dash means no current reading for that runner. These counters reset on
a new attempt and have no effect on split times, ranking or finish rules.

During a timed segment P1 through P8 are ranked by completed route
missions, then cumulative time at the latest split. The clock stops
independently for each runner. The demo P2 repeats P1's progress.
An amber **+s.mmm** beside a split is that runner's gap to the fastest
time seen at the same split this race. Each PC builds this from the
updates it receives, so a split missed during a network gap shows none.
The host can reset with F6 > Reset race. Esc > GhostRun > Ghost and display > Details shows the observed mission
script and last pass key while tracking a route.

Story.h pairs mission threads with GTA's latest
mission passed keys (SCM opcode 0318). King in Exile sets no key.
Its step passes when global $2163 rises from 0 to 1 after the CATCUT
phone call was seen running. A save that already completed it never splits. The tracker requires the expected
thread before advancing on a changed pass key. Cleanup without a pass
leaves the runner on the same step. Local splits are sampled during
gameplay, so frame rate and LAN delays can affect precision.

End of the Line parts 1, 2 and 3 have separate splits. Select 084 to 086 for
all three, or set both endpoints to the same part to time just that part.
Some steps, including the Jizzy cutscene and Fish in a Barrel, have
no separate NMG save. They still count when a range spans them.

- Both busted warps split when CJ is arrested.
- The Jizzy cutscene splits when `$SYNDICATE_TOTAL_PASSED_MISSIONS` reaches 2.
- Gang territories 1 and 2 (78 and 80) split when Grove 4 Life or Cut Throat
  Business starts.

These steps start right after the previous split and never count a
failure.

Mission dupes are supported. Every story step also passes when its strand
counter (for example `$WUZIMU_TOTAL_PASSED_MISSIONS`) reaches its value
during the race, the value the autosplitter splits on. A duped mission
raises its counter by two, so the mission it skips splits as soon as the
route reaches it, without being played. Learning to Fly uses its own
flag, because a Verdant Meadows dupe skips N.O.E., not the school. A save that is already past the event does not split. Complete
the steps in order. Skipping one can leave the tracker waiting.

## Starting conditions

Choose **More settings > Starting conditions** in Segment setup. Return to setup to apply the checkpoint. **Offline**, custom settings apply once
when the slot 8 fade clears. **Online**, including the one-PC demo,
settings apply once at GO. Press F9 to ready and F10 to start as host.
Esc > GhostRun > Ghost and display > Details shows live HP, armour and total ammo when holding a supported
firearm.

Original preserves the current game value. Left and Right cycle values.
Health ranges from 1 to 100, capped at CJ's maximum. Armour ranges from
0 to 100. Shift changes these in steps of ten. Left from Original selects
the maximum.

The hour and weather come from the save. Only the LV stadium practice
start adjusts the weekday to select the event.
GTA's own weather pattern follows from there, the same on every PC that
loads the same save.

Each guest must prepare the same setup locally or receive the shared files before F9.
Retrying a mission does not refill health or reset time. Settings stay in memory and
leave the built-in save packs unchanged.

### Starting weapons

Open **More settings**, then **Starting conditions** or **Loadout**.
Use Left/Right on **Preset** to choose a set. **Original** keeps the
checkpoint inventory. **Five firearms** keeps the previous five-gun set.
**All 12 slots** fills every editable slot. Changing the preset resets
all 12 choices, including those on the second page.

The first page covers handguns, shotguns, SMGs and assault rifles.
Open **More weapons** for rifles, heavy weapons, explosives, tools,
melee weapons, special equipment, brass knuckles and gifts.
Satchel charges automatically include the detonator in its own slot.

- Left/Right cycles the weapons in that slot. Original leaves that slot
  and its ammunition untouched. Other slots and equipment stay unchanged.
- On a chosen weapon, hold Shift with Left/Right to adjust ammo by ten.
  Ctrl changes ammo by one and Ctrl + Shift by a hundred. The range is 1 to 999 total rounds,
  including the loaded magazine. Changing weapons selects a default count.
  Melee weapons, equipment, brass knuckles and gifts have no ammo setting.
- Apply the segment to confirm the list. Changing any item or ammo count requires
  every guest to confirm the new setup.

The plugin requests local models while the checkpoint loads. If a check
fails, try Original and reload the checkpoint. Online grants happen once
at GO. Offline grants happen once after the fade. Switch weapons normally
to equip them. Ordinary pickups, ammo use and mission inventory changes
continue after the start.

## Ready check and practice clock

Press F9 to toggle ready. The loopback P2 is automatically ready.
Before pressing F10, P1 should check that everyone expected is online.
The host counts ready updates less than half a second old from the same
round. For segments, each runner sends a fingerprint of the checkpoint
catalogue, mission mapping, split order, route and settings. If P1 sees a setup
mismatch, check the indicated player's ASI and pack, then prepare again.

For a prepared segment, F10 loads slot 8 and waits up to 30 seconds for
all runners. A centered three-second countdown starts once everyone is ready. Each guest automatically confirms
the countdown. P1 cancels if a guest hasn't confirmed by the last half
second, the roster changes, an update goes stale or someone unreadies
with F9. These checks run through the host's first frame at GO. After a
cancellation, check the online count and ready up again. A verified grid
hold stays in place unless the setup changes or the hold times out.

Guests wait for the host's GO packet. If the first one is lost, the next
race update can confirm the start. Missing the countdown, falling over
1.5 seconds behind at GO, or reconnecting mid-race puts a guest in WATCH.
The host can use **F6 > Reset race** to reload a prepared segment or
**Stop race** to release all runners. Leaving the room releases the hold.

The top HUD timer follows host elapsed time between network updates.
Guests can lag by network and frame delay. The clock keeps running through
failures, replay skips and pauses. A separate timer tracks active ghost takes.
Late joiners see WATCH. The countdown freezes local simulation for ready
participants until GO. F9 cancels during the countdown. Escape after GO
still counts against race time, including on guests. If Windows suspends the game entirely,
its ghost may disappear until it resumes.

## Local recording

To share a reference, stop recording and select **Esc > GhostRun > Ghost and display > Save reference
replay**. This creates a timestamped `GhostRun-YYYYMMDD-HHMMSS.grr` beside
the ASI. Select it in the title lobby on a later launch. Exported takes
retain movement, orientation, vehicle and timing data. Shared playback uses
an outline because meshes and animation caches remain local. Export never
overwrites another take. Start recording at your intended GO point.

During gameplay use F6 > Record ghost to begin or stop a recording,
Play last take to play from the beginning or stop playback, and HUD to
toggle the HUD. Recording again
replaces the in-memory take. Closing the game clears it. Sampling targets
20 Hz, limited by rendered frames, with space for about 30 minutes. The
clock includes pauses and time spent away from the game.

GTA retains F1 through F3 and its own replay file. While CReplay reports
playback, the recorder holds the last live pose until gameplay resumes.
Elapsed time continues. An active ghost playback keeps playing during a local
native replay using the viewer's last live area, with the HUD hidden.
The plugin never samples GTA's temporary player. To check a fade skip, start a
recording, perform the usual replay skip, move a few steps, then stop
it and play it back. Check that the native replay path is absent.

Experimental replay crash workaround for the US executable with the
redirected DealWithNewPedPacket at 0x156ED70. Both with and without
GhostRunSA, the Ryder test crashed at 0x45C7D4 reading a null clothing
packet. The guarded call at 0x156EE60 leaves CJ's current descriptor
intact when the packet is missing. GTA still rebuilds the player.
The Ryder test confirmed the guard activated and gameplay resumed.
The guard now runs silently. Check repeated F1
entry and exit, CJ's appearance, and control after returning to play.
Removing the ASI with the game closed disables the workaround.

Walk away from the starting point before playback. Turn on Esc > GhostRun > Ghost and display > Details and watch the diagnostic HUD
line while the recorded runner is on screen.

- MESH means the preview submitted translucent geometry with depth testing.
- FLAT means the same geometry is drawn without depth testing because the
  expected camera projection was unavailable. It can show through walls.
- WIRE means no drawable triangles were available for this frame.

The local preview copies the main CJ mesh and samples his skeleton on foot,
on bicycles, on motorcycles and on the quad. Local recordings and live ghosts
show the rider with the bike and the jetpack on the wearer's back.
When GTA starts a driver or passenger entry task, the target vehicle is
recorded alongside CJ until entry or cancellation. Approaching a parked
car without starting the task does not select it. Vehicle and jetpack parts
keep their relative transforms from first capture.
The renderer shades the mesh in cyan without the original textures.
Car occupants, wheel animation and subsequent damage changes are omitted.
Recordings filter interiors by area code only, so reused interiors can overlap.
Each recording supports 24 mesh entries and up to 48 MiB of bone transforms.
If the limits are reached, remaining uncached poses use outlines.

## Build and test

Run from the repository root in an x86 Native Tools Command Prompt for VS 2022.
Put all three packs from the matching release ZIP in `build/`. To rebuild them
from local saves, keep the numbered NMG saves and Replays folder in
`games/gta-sa/nmg save/`. Put the four school saves in its `Schools/`
folder and the four race and challenge saves in `RaceStarts/`. Keep
`LS Courier.b`, `SF Courier.b` and `LV Courier.b` directly in
`games/gta-sa/nmg save/`. The practice pack builder also accepts all
seven files in one directory via `--saves`. Use the names in
`Schools.inc` and `RaceStarts.inc` with the `.b` extension.

```bat
msbuild GhostRunSA.vcxproj /p:Configuration=Release /p:Platform=Win32
if not exist build\V1.grpack python catalogue.py --pack build\V1.grpack
if not exist build\SideMissions.grpack python catalogue.py --side --pack build\SideMissions.grpack
if not exist build\RaceStarts.grpack python -m tools.satrace.practice_pack --output build\RaceStarts.grpack
python tests/run.py
```

`Tests.exe` runs eight independent loopback sessions with simulated race times
and mission passes. This checks the encrypted relay, readiness, countdown,
a retry, split order and separate finishes. It also checks activity progress,
transfers a synthetic save over loopback and tests protected temporary slots.
Measure actual start skew on
separate PCs in gameplay.

GridTests uses simulated game memory, a test clipboard, mock inventory calls
and a loopback mirror. Keep GhostRunLAN.ini, GhostRunSA.ini and
GhostRunRoomCode.txt out of build. Its fixed base applies
only to the test executable. Check real model loading and weapon switching
in DxWnd after changing the game integration.

Run `python package.py` after building the plugin and preparing all three
packs in `build/`. It verifies their contents against the catalogues and
writes two ZIPs to `dist`: `GhostRunSA-p<protocol>-<hash>.zip` with the
supplied saves unchanged, and `-no-pack.zip` for players who already have
them. Both include the ASI, SHA256SUMS.txt, example INIs, README.md,
RELEASE_NOTES.md and INSTALL.txt. Neither contains an executable.

GhostRunPack.exe is a separate release file. The script writes it to
`dist/GhostRunPack-<hash>` and says **CHANGED** only when that build is new.
Otherwise the last released copy is still current. The hash is stable when
you rebuild in the same checkout.
Close GTA and back up your previous files before copying the update by hand.
To restore the previous build, close GTA and copy those backups back.

The Release build also builds GhostRunPack.exe. GridTests runs it to
test sharing between two local clients. `test_pack.py` checks pairing,
bad inputs and damaged packs. `test_package.py` uses both Release binaries
and the built-in packs to verify both ZIPs, their checksums and the separate tool.

Run `python catalogue.py` for V1 and `python catalogue.py --side` for the
Zero, Cesar and Heist folders in `games/gta-sa/nmg save`. Use `--saves PATH`
for another directory. To rebuild, drag the NMG folder onto GhostRunPack.exe
and choose a pack, or use the commands above. Choose a new destination or
back up the previous file first. The tool uses Checkpoints.inc, Schools.inc,
SideMissions.inc and V1Replays.inc. Only use catalogue.py --write after reviewing
a trusted replacement set. To copy a verified save to an empty slot from PowerShell, run

```powershell
python catalogue.py --install 2 "$([Environment]::GetFolderPath('MyDocuments'))\GTA San Andreas User Files\GTASAsf8.b"
```

Checkpoint 2 prepares Ryder. Checkpoints 11 and 12 use the mission
progress inside the supplied saves because the source filenames for
Sweet's Girl and Cesar Vialpando are reversed.

Race.h accepts a separate ordered list of mission identifiers and explicit
start, pass and failure events. The test uses synthetic IDs and millisecond
timestamps. Missions.h supplies the live observer for the supported US build.
