"""Bundle a tested GhostRunSA build for another PC. Reads local files only.

The output folder and zip hold the ASI, the verified V1 pack, checksums,
an example LAN config without keys, and install/rollback scripts. Room
INIs from room.py are never included: send each guest their own file.
"""
import argparse
import hashlib
import json
import re
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SAVE = 202752
# The US 1.0 executable this build was tested with. Other copies may work
# when the plugin's own signature checks pass, but are untested.
TESTED_EXE = "A5112E9CBBB0D06F271399697ABE2A4E76AA8EA94568F51DFEA19117518D7521"


def sha256(data):
    return hashlib.sha256(data).hexdigest().upper()


def protocol():
    match = re.search(r"constexpr BYTE protocol=(\d+);", (HERE / "Lan.h").read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Protocol constant not found in Lan.h")
    return int(match.group(1))


def verify_pack(data):
    """Check every block against Checkpoints.inc, in catalogue order."""
    digests = [json.loads("[" + line[1:-2] + "]")[4]
               for line in (HERE / "Checkpoints.inc").read_text(encoding="utf-8").splitlines()
               if line.startswith("{")]
    if len(digests) != 131 or len(data) != SAVE * len(digests):
        raise ValueError("Pack size does not match the 131-entry catalogue")
    for i, digest in enumerate(digests):
        if hashlib.sha256(data[i * SAVE:(i + 1) * SAVE]).hexdigest() != digest:
            raise ValueError(f"Pack block {i} does not match Checkpoints.inc")


SETTINGS_INI = """; Copy to GhostRunSA.ini beside GhostRunSA.asi and set your name.
[Player]
Name=Player

[Host]
; Only the host needs this section. Internet room through relay.py:
;Relay=relay.example.com:29571
; LAN room: leave Relay out. Address defaults to this PC's LAN IP.
;Address=192.168.1.25
;Port=29570
"""

EXAMPLE_INI = """; Example only. Generate real files with room.py on the host:
;   python room.py 192.168.1.25 --players 4 --names Jeff,Kacper,Sam,Alex
; Each guest receives only their own guest-N\\GhostRunLAN.ini privately.
; Rename it to GhostRunLAN.ini beside GhostRunSA.asi. Never share keys.
; Internet rooms use the relay instead of Host/Port:
;   python room.py --relay 203.0.113.5:29571 --players 4
; which writes Relay=, RelayRoom= and RelayToken= lines.
[LAN]
Host=192.168.1.25
Port=29570
Slot=1
; Key1=<64 hex characters from room.py>
; Name0=Host
; Name1=You
"""

INSTALL_PS1 = r"""# Install GhostRunSA from this folder. Close GTA first.
param([Parameter(Mandatory=$true)][string]$GameDir)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (Get-Process gta_sa -ErrorAction SilentlyContinue) { throw 'Close GTA San Andreas first.' }
$exe = Join-Path $GameDir 'gta_sa.exe'
if (-not (Test-Path $exe)) { throw "gta_sa.exe not found in $GameDir" }
foreach ($line in Get-Content (Join-Path $here 'SHA256SUMS.txt')) {
    $hash, $name = $line -split '\s+\*?', 2
    if ((Get-FileHash (Join-Path $here $name)).Hash -ne $hash) { throw "Package file $name is corrupt." }
}
if ((Get-FileHash $exe).Hash -ne '@EXE@') {
    Write-Warning 'gta_sa.exe differs from the tested US 1.0 copy. The plugin disables itself if its checks fail.'
}
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
foreach ($name in 'GhostRunSA.asi', 'GhostRunSA.v1') {
    $source = Join-Path $here $name
    if (-not (Test-Path $source)) { continue }
    $target = Join-Path $GameDir $name
    if (Test-Path $target) {
        if ((Get-FileHash $target).Hash -eq (Get-FileHash $source).Hash) { "$name already installed"; continue }
        Copy-Item $target "$target.before-$stamp.bak"
        "Backed up $name to $name.before-$stamp.bak"
    }
    Copy-Item $source $target -Force
    if ((Get-FileHash $target).Hash -ne (Get-FileHash $source).Hash) { throw "Copy of $name failed verification." }
    "Installed $name"
}
'Done. Saves, SilentPatch and GhostRunLAN.ini were not touched.'
"""

ROLLBACK_PS1 = r"""# Restore the newest GhostRunSA backup made by install.ps1. Close GTA first.
param([Parameter(Mandatory=$true)][string]$GameDir)
$ErrorActionPreference = 'Stop'
if (Get-Process gta_sa -ErrorAction SilentlyContinue) { throw 'Close GTA San Andreas first.' }
foreach ($name in 'GhostRunSA.asi', 'GhostRunSA.v1') {
    $backup = Get-ChildItem $GameDir -Filter "$name.before-*.bak" | Sort-Object Name | Select-Object -Last 1
    if (-not $backup) { "No backup for $name"; continue }
    Copy-Item $backup.FullName (Join-Path $GameDir $name) -Force
    "Restored $name from $($backup.Name)"
}
"""


def install_text(proto, asi_hash, with_pack):
    pack_line = ("GhostRunSA.v1   131 verified V1 checkpoints (needed for V1 segments)\n"
                 if with_pack else
                 "GhostRunSA.v1   not included. Build it with catalogue.py --pack or use custom saves.\n")
    return f"""GhostRunSA protocol {proto}
==========================

For GTA San Andreas 1.0 US through DxWnd, beside SilentPatchSA.
Every PC in a room needs this same protocol {proto} build.

Files
GhostRunSA.asi  plugin, SHA-256 {asi_hash}
{pack_line}install.ps1     backs up and installs, then verifies
rollback.ps1    restores the newest backup made by install.ps1
GhostRunSA.example.ini   copy to GhostRunSA.ini and set your name
GhostRunLAN.example.ini  format reference only, contains no keys

Install (GTA closed), in PowerShell from this folder:
  powershell -ExecutionPolicy Bypass -File .\\install.ps1 -GameDir "C:\\path\\to\\gta"
Copy GhostRunSA.example.ini to GhostRunSA.ini beside the ASI and set
[Player] Name. Without a room, F8 starts a one-PC loopback demo.

Rooms (in gameplay, disconnected):
  Host:  set [Host] Relay= (or nothing for LAN), press Shift+F8 twice.
         The room code is copied to the clipboard and saved in
         GhostRunRoomCode.txt. Share it privately; it works like a password.
  Guest: copy the room code, press Shift+F8, then F8 to join.

Rollback (GTA closed):
  powershell -ExecutionPolicy Bypass -File .\\rollback.ps1 -GameDir "C:\\path\\to\\gta"
To remove the plugin entirely, delete GhostRunSA.asi with GTA closed.

Controls
F8   connect / leave          Shift+F8  create room / use copied room code
F4   segment menu (F6 inside: mission order)
F11  prepare slot 8           Ctrl+F11  host: share own save (slot 1-7)
F9   ready / unready          F10  host: start countdown
Ctrl+F10  host: reset race    Ctrl+F9   manual finish
F5/F6  record / play ghost    F7   HUD    Shift+F7  details

Load slot 8 through GTA's Load Game menu after F11, then press F9.
Internet rooms go through the host's relay: no router port forwarding.
Never port-forward a direct LAN room to the Internet.
See README.md in the repository for the full guide.
"""


def build(output, include_pack):
    proto = protocol()
    asi = (HERE / "build" / "Release" / "GhostRunSA.asi").read_bytes()
    if asi[:2] != b"MZ":
        raise ValueError("build/Release/GhostRunSA.asi is not a PE file")
    files = {"GhostRunSA.asi": asi}
    if include_pack:
        pack = (HERE / "build" / "GhostRunSA.v1").read_bytes()
        verify_pack(pack)
        files["GhostRunSA.v1"] = pack
    files["install.ps1"] = INSTALL_PS1.replace("@EXE@", TESTED_EXE).encode()
    files["rollback.ps1"] = ROLLBACK_PS1.encode()
    files["GhostRunLAN.example.ini"] = EXAMPLE_INI.encode()
    files["GhostRunSA.example.ini"] = SETTINGS_INI.encode()
    files["INSTALL.txt"] = install_text(proto, sha256(asi), include_pack).encode()

    name = f"GhostRunSA-p{proto}-{sha256(asi)[:8]}"
    folder = Path(output) / name
    folder.mkdir(parents=True, exist_ok=False)
    for file, data in files.items():
        (folder / file).write_bytes(data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
                                    if file.endswith((".ps1", ".txt", ".ini")) else data)
    # SHA256SUMS lists the bytes as written, including CRLF line endings.
    sums = "".join(f"{sha256((folder / f).read_bytes())} *{f}\r\n" for f in files)
    (folder / "SHA256SUMS.txt").write_bytes(sums.encode())
    archive = folder.with_suffix(".zip")
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
        for file in sorted(folder.iterdir()):
            z.write(file, f"{name}/{file.name}")
    print(f"Packaged {folder}\nArchive  {archive}\nASI      {sha256(asi)}")
    return folder


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=HERE / "dist")
    parser.add_argument("--no-pack", action="store_true", help="Leave out GhostRunSA.v1")
    args = parser.parse_args()
    build(args.output, not args.no_pack)
