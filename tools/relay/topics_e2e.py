"""Run build/LiveTests.exe against relay.py on loopback: UDP with a restart, TCP, and the fallback to TCP."""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from relay_e2e import free_port

HERE = Path(__file__).resolve().parent
EXE = HERE.parents[1] / "build" / "LiveTests.exe"


def start(port, *options):
    relay = subprocess.Popen([sys.executable, str(HERE / "relay.py"), "--bind", "127.0.0.1", "--port", str(port),
                              *options], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    line = relay.stdout.readline()
    if "listening" not in line:
        raise SystemExit(f"Relay failed to start: {line}")
    return relay


def scenario(mode):
    port = free_port()
    relay = start(port, *(["--no-tcp"] if mode == "udp" else ["--no-udp"]))
    test = subprocess.Popen([str(EXE), str(port), mode], text=True,
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = []
    try:
        for line in test.stdout:
            if line.strip() != "RESTART":
                output.append(line)
                continue
            relay.kill()
            relay.wait()
            relay = start(port, *(["--no-tcp"] if mode == "udp" else ["--no-udp"]))
            test.stdin.write("\n")
            test.stdin.flush()
        code = test.wait(60)
    finally:
        test.kill()
        relay.kill()
        log = relay.communicate()[0]
    if code or "Traceback" in log:
        raise SystemExit(f"{mode} failed with {code}\n{''.join(output)}\n{log}")
    return "".join(output).strip()


if __name__ == "__main__":
    with ThreadPoolExecutor() as pool:
        for text in pool.map(scenario, ("udp", "tcp", "fallback")):
            print(text)
