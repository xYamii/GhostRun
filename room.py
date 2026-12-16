"""Create one private LAN configuration per player. No network access."""
import argparse
import ipaddress
from pathlib import Path
import secrets


def create(address, players, port, output):
    ip = ipaddress.IPv4Address(address)
    if not any(ip in ipaddress.ip_network(net) for net in
               ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "127.0.0.0/8")):
        raise ValueError("Choose the host's private LAN IPv4 address")
    if not 2 <= players <= 8 or not 1024 <= port <= 65535:
        raise ValueError("Expected 2-8 players and a port from 1024 to 65535")
    output.mkdir(parents=True, exist_ok=False)
    keys = {i: secrets.token_hex(32) for i in range(1, players)}
    for slot in range(players):
        folder = output / (f"guest-{slot}" if slot else "host")
        folder.mkdir()
        config = f"[LAN]\nHost={ip}\nPort={port}\nSlot={slot}\n"
        for i, key in keys.items():
            if slot in (0, i):
                config += f"Key{i}={key}\n"
        with (folder / "GhostRunLAN.ini").open("x", encoding="ascii") as f:
            f.write(config)
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", help="Host PC's private IPv4 address")
    parser.add_argument("--players", type=int, default=2)
    parser.add_argument("--port", type=int, default=29570)
    args = parser.parse_args()
    folder = Path(__file__).resolve().parent / "rooms" / secrets.token_hex(5)
    print(create(args.host, args.players, args.port, folder))
    print("Keep host private. Share each guest's file only with that guest.")
