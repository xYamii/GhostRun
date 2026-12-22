"""Read-only race tournament trace for GTA San Andreas 1.0 US (phase 1 of
games/gta-sa/RACE_TOURNAMENTS.md).

Attaches to a running gta_sa.exe with PROCESS_VM_READ only, samples script
state every few milliseconds and writes a tab-separated log. It never
writes game memory, injects code or touches game files.

    python tools/satrace/sa_race_trace.py --out research/logs/little-loop-win.tsv

    python tools/satrace/sa_race_trace.py --where

--where only guides you to the four tournament markers: distance, compass
direction and which way to turn, refreshed twice a second. No log.

Type a line and press Enter at any time to add a NOTE row (for example
"crossed final checkpoint" or "results screen"). Ctrl+C stops.
"""
import argparse
import os
import ctypes
import ctypes.wintypes as wt
import sys
import threading
import time

# GTA SA 1.0 US addresses, as used by GhostRunSA (Missions.h, Live.h).
SCRIPT_POOL = 0xA8B430      # 96 CRunningScript slots
SCRIPT_SIZE = 0xE0
SCRIPT_SLOTS = 96
GLOBALS = 0xA49960          # main.scm globals, 4 bytes each
MISSION_LOCALS = 0xA48960   # locals of the running mission, 4 bytes each
LOCAL_COUNT = 1024
PASS_KEY = 0xB78A00         # last mission-passed text key (8 chars)
PLAYER_PED = 0xB7CD98
GAME_TIMER = 0xB7CB84       # CTimer::m_snTimeInMilliseconds (unverified)
MENU_ACTIVE = 0xBA67A4
CODE_PAUSE = 0xB7CB48
USER_PAUSE = 0xB7CB49
FADE = 0xB6FC24             # float, 255 = fully faded

# Globals named in RACE_TOURNAMENTS.md and research/phase1-findings.md:
# driving school (86), story strand (593), mission lock (409), the
# tournament marker gate (1398), the race deadline (6960) and RACES_WON.
WATCHED_GLOBALS = [86, 121, 352, 409, 593, 1398, 2209, 6960] + list(range(2300, 2327))
RACE_STATE_LOCAL = 49       # CPRACE L49, see phase1-findings.md

PROCESS_VM_READ = 0x0010
PROCESS_QUERY_INFORMATION = 0x0400
TH32CS_SNAPPROCESS = 0x2

k32 = ctypes.WinDLL("kernel32", use_last_error=True)


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", ctypes.c_long), ("dwFlags", wt.DWORD),
                ("szExeFile", ctypes.c_wchar * 260)]


def find_pid(name="gta_sa.exe"):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    entry = PROCESSENTRY32W()
    entry.dwSize = ctypes.sizeof(entry)
    ok = k32.Process32FirstW(snap, ctypes.byref(entry))
    try:
        while ok:
            if entry.szExeFile.lower() == name:
                return entry.th32ProcessID
            ok = k32.Process32NextW(snap, ctypes.byref(entry))
    finally:
        k32.CloseHandle(snap)
    return None


class Reader:
    def __init__(self, pid):
        self.h = k32.OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, False, pid)
        if not self.h:
            raise SystemExit(f"OpenProcess failed: {ctypes.get_last_error()}")

    def read(self, address, size):
        buf = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(self.h, ctypes.c_void_p(address), buf, size, ctypes.byref(got)) \
                or got.value != size:
            return None
        return buf.raw

    def u32(self, address):
        b = self.read(address, 4)
        return int.from_bytes(b, "little") if b else None

    def i32(self, address):
        b = self.read(address, 4)
        return int.from_bytes(b, "little", signed=True) if b else None

    def f32(self, address):
        b = self.read(address, 4)
        return ctypes.c_float.from_buffer_copy(b).value if b else None


def threads(r):
    raw = r.read(SCRIPT_POOL, SCRIPT_SIZE * SCRIPT_SLOTS)
    out = set()
    if not raw:
        return out
    for i in range(SCRIPT_SLOTS):
        s = raw[i * SCRIPT_SIZE:(i + 1) * SCRIPT_SIZE]
        # Every active thread. TRACE is not a mission: mark missions with *.
        if s[0xC4]:
            name = s[8:16].split(b"\0")[0].decode("ascii", "replace")
            out.add(name + ("*" if s[0xDC] else ""))
    return out


def player(r):
    ped = r.u32(PLAYER_PED)
    if not ped:
        return "no-ped"
    state = r.u32(ped + 0x530)
    car = r.u32(ped + 0x58C) or 0
    entity = car or ped
    matrix = r.u32(entity + 0x14)
    pos = (r.f32(matrix + 0x30), r.f32(matrix + 0x34), r.f32(matrix + 0x38)) if matrix else (None,) * 3
    model = int.from_bytes(r.read(car + 0x22, 2) or b"\0\0", "little") if car else 0
    fmt = lambda v: "?" if v is None else f"{v:.1f}"
    return f"state={state} car_model={model} pos={fmt(pos[0])},{fmt(pos[1])},{fmt(pos[2])}"


# Script marker centres from research/phase1-findings.md (G562-573).
MARKERS = [("LS  Los Santos (Little Loop)", 1766.134, -1704.228, 12.473),
           ("SF  San Fierro", -1922.922, 282.715, 40.039),
           ("LV  Las Venturas road", 1636.916, 912.948, 9.689),
           ("AIR LV Airport", 1701.690, 1649.193, 9.630)]


def where(r):
    import math
    compass = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
    while True:
        ped = r.u32(PLAYER_PED)
        car = r.u32(ped + 0x58C) if ped else 0
        matrix = r.u32((car or ped) + 0x14) if ped else 0
        if not matrix:
            print("waiting for the player...", end="\r")
            time.sleep(0.5)
            continue
        x, y, z = (r.f32(matrix + 0x30), r.f32(matrix + 0x34), r.f32(matrix + 0x38))
        fx, fy = r.f32(matrix + 0x10), r.f32(matrix + 0x14)
        facing = math.degrees(math.atan2(fx, fy)) % 360   # 0 = north (+y)
        lines = [f"You: {x:8.1f} {y:8.1f} {z:6.1f}   facing {compass[int((facing+22.5)//45)%8]}"]
        for name, mx, my, mz in MARKERS:
            dx, dy = mx - x, my - y
            dist = math.hypot(dx, dy)
            bearing = math.degrees(math.atan2(dx, dy)) % 360
            turn = (bearing - facing + 540) % 360 - 180
            hint = "AT THE MARKER - walk in on foot" if math.hypot(dist, mz - z) < 3 else \
                "ahead" if abs(turn) < 20 else f"turn {'right' if turn > 0 else 'left'} {abs(turn):.0f} deg"
            lines.append(f"  {name:30s} {dist:7.0f} m  {compass[int((bearing+22.5)//45)%8]:2s}  {hint}")
        os.system("cls")
        print("\n".join(lines))
        time.sleep(0.5)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", help="TSV log to write")
    ap.add_argument("--where", action="store_true", help="guide to the tournament markers instead of logging")
    ap.add_argument("--interval", type=float, default=0.004, help="sample period in seconds")
    ap.add_argument("--pose", type=float, default=0.25, help="player pose period in seconds")
    args = ap.parse_args()
    pid = find_pid()
    if not pid:
        raise SystemExit("gta_sa.exe is not running")
    r = Reader(pid)
    if args.where:
        try:
            where(r)
        except KeyboardInterrupt:
            return
    if not args.out:
        ap.error("--out is required unless --where is given")
    log = open(args.out, "w", encoding="utf-8", buffering=1)
    log.write("wall_ms\tgta_ms\tevent\tdetail\n")
    start = time.perf_counter()
    lock = threading.Lock()

    def emit(event, detail=""):
        with lock:
            log.write(f"{int((time.perf_counter()-start)*1000)}\t{r.u32(GAME_TIMER)}\t{event}\t{detail}\n")

    def notes():
        for line in sys.stdin:
            if line.strip():
                emit("NOTE", line.strip())
    threading.Thread(target=notes, daemon=True).start()

    prev_threads, prev_key, prev_globals, prev_locals = set(), None, {}, None
    prev_flags, last_pose = None, 0.0
    emit("START", f"pid={pid}")
    try:
        while True:
            now = time.perf_counter()
            t = threads(r)
            for name in sorted(t - prev_threads):
                emit("THREAD+", name)
            for name in sorted(prev_threads - t):
                emit("THREAD-", name)
            prev_threads = t
            key = (r.read(PASS_KEY, 8) or b"").split(b"\0")[0].decode("ascii", "replace")
            if key != prev_key:
                emit("PASSKEY", key)
                prev_key = key
            for g in WATCHED_GLOBALS:
                v = r.i32(GLOBALS + 4 * g)
                if prev_globals.get(g) != v:
                    emit("GLOBAL", f"{g}={v} (was {prev_globals.get(g)})")
                    prev_globals[g] = v
            fade = r.f32(FADE)
            flags = (r.read(MENU_ACTIVE, 1), r.read(CODE_PAUSE, 1), r.read(USER_PAUSE, 1),
                     None if fade is None else round(fade))
            if flags != prev_flags:
                emit("FLAGS", f"menu={flags[0]!r} code_pause={flags[1]!r} user_pause={flags[2]!r} fade={flags[3]}")
                prev_flags = flags
            # Mission locals only mean something while a mission script runs.
            if "cprace*" in {n.lower() for n in t}:
                raw = r.read(MISSION_LOCALS, 4 * LOCAL_COUNT)
                if raw:
                    cur = [int.from_bytes(raw[4*i:4*i+4], "little", signed=True) for i in range(LOCAL_COUNT)]
                    if prev_locals is None or cur[RACE_STATE_LOCAL] != prev_locals[RACE_STATE_LOCAL]:
                        emit("STATE", f"L49={cur[RACE_STATE_LOCAL]}")
                    if prev_locals is None:
                        emit("LOCALS0", " ".join(f"{i}={v}" for i, v in enumerate(cur) if v))
                    else:
                        changed = [f"{i}={v} (was {prev_locals[i]})" for i, v in enumerate(cur) if v != prev_locals[i]]
                        if changed:
                            emit("LOCAL", "; ".join(changed))
                    prev_locals = cur
            elif prev_locals is not None:
                emit("LOCALS-END")
                prev_locals = None
            if now - last_pose >= args.pose:
                emit("POSE", player(r))
                last_pose = now
            time.sleep(args.interval)
    except KeyboardInterrupt:
        emit("STOP")


if __name__ == "__main__":
    main()
