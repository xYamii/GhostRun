"""Start relay.py on loopback, run build/RelayTests.exe against it, then stop it."""
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def main():
    port = free_port()
    relay = subprocess.Popen([sys.executable, str(HERE / "relay.py"), "--bind", "::",
                              "--port", str(port), "--report", "1"],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        line = relay.stdout.readline()
        if "listening" not in line:
            raise SystemExit(f"Relay failed to start: {line}")
        exe = str(HERE.parents[1] / "build" / "RelayTests.exe")
        result = subprocess.run([exe, str(port)], timeout=60)
        if result.returncode == 0:
            # Generated room files must interoperate with the plugin's parser.
            sys.path.insert(0, str(HERE))
            import room
            with tempfile.TemporaryDirectory() as temp:
                # Host and guest 1 over IPv6, guest 2 over IPv4: one dual-stack room.
                folder = room.create(None, 3, 29570, Path(temp) / "room", ["Host", "A", "B"],
                                     f"[::1]:{port}")
                files = [folder / "host" / "GhostRunLAN.ini"] + \
                        [folder / f"guest-{i}" / "GhostRunLAN.ini" for i in (1, 2)]
                text = files[2].read_text(encoding="ascii")
                files[2].write_text(text.replace(f"Relay=[::1]:{port}", f"Relay=127.0.0.1:{port}"),
                                    encoding="ascii")
                assert f"Relay=127.0.0.1:{port}" in files[2].read_text(encoding="ascii")
                result = subprocess.run([exe, str(port)] + [str(f) for f in files], timeout=60)
        time.sleep(1.2)
    finally:
        relay.terminate()
        output = relay.communicate(timeout=10)[0]
    print(output.strip().splitlines()[-1] if output.strip() else "(no relay report)")
    if result.returncode:
        return result.returncode
    # TCP-only relay: clients must fall back from UDP on their own.
    port = free_port()
    relay = subprocess.Popen([sys.executable, str(HERE / "relay.py"), "--bind", "::", "--no-udp",
                              "--port", str(port), "--report", "1"],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        line = relay.stdout.readline()
        if "listening" not in line or "TCP" not in line:
            raise SystemExit(f"TCP relay failed to start: {line}")
        result = subprocess.run([str(HERE.parents[1] / "build" / "RelayTests.exe"), str(port), "tcp"], timeout=60)
        time.sleep(1.2)
    finally:
        relay.terminate()
        output = relay.communicate(timeout=10)[0]
    print(output.strip().splitlines()[-1] if output.strip() else "(no relay report)")
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
