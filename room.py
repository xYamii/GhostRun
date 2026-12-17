"""Create one private LAN or relay configuration per player. No network access."""
import argparse
import hashlib
import re
import ipaddress
from pathlib import Path
import secrets


def check_names(names, players):
    """Names are optional HUD labels: 1-12 printable ASCII characters each."""
    if names is None:
        return []
    if len(names) != players:
        raise ValueError(f"Give exactly {players} names, host first")
    for name in names:
        if not (1 <= len(name) <= 12 and name == name.strip() and
                all(" " <= c <= "~" for c in name) and not any(c in name for c in ";=[]()")):
            raise ValueError(f"Invalid name {name!r}: use 1-12 ASCII characters without ; = [ ] ( )")
    if len({n.lower() for n in names}) != len(names):
        raise ValueError("Names must be unique")
    return names


HOSTNAME = re.compile(r"^(?=.{1,63}$)[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?$")


def parse_relay(relay):
    """relay.py server as name:port, IPv4:port or [IPv6]:port."""
    address, colon, port = relay.rpartition(":")
    if not colon or not address:
        raise ValueError("Relay must be IPv4:port or [IPv6]:port, e.g. [2001:db8::1]:29571")
    if not port.isdigit() or not 1024 <= int(port) <= 65535:
        raise ValueError("Relay port must be from 1024 to 65535")
    if address.startswith("["):
        if not address.endswith("]"):
            raise ValueError("Write IPv6 relays as [address]:port")
        ip = ipaddress.IPv6Address(address[1:-1])
        if ip.scope_id:
            raise ValueError("Use a global IPv6 address without a %scope")
        return f"[{ip.compressed}]:{int(port)}"
    if ":" in address:
        raise ValueError("Put IPv6 relay addresses in brackets: [address]:port")
    try:
        return f"{ipaddress.IPv4Address(address)}:{int(port)}"
    except ValueError:
        if not HOSTNAME.match(address) or address.replace(".", "").isdigit():
            raise ValueError("Relay must be a DNS name, IPv4 or [IPv6] address with :port")
        return f"{address.lower()}:{int(port)}"


def create(address, players, port, output, names=None, relay=None):
    if relay:
        relay = parse_relay(relay)
    else:
        ip = ipaddress.IPv4Address(address)
        if not any(ip in ipaddress.ip_network(net) for net in
                   ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "127.0.0.0/8")):
            raise ValueError("Choose the host's private LAN IPv4 address")
    if not 2 <= players <= 8 or not 1024 <= port <= 65535:
        raise ValueError("Expected 2-8 players and a port from 1024 to 65535")
    names = check_names(names, players)
    output.mkdir(parents=True, exist_ok=False)
    keys = {i: secrets.token_hex(32) for i in range(1, players)}
    # Relay tokens: the room ID commits to the host token, and the host
    # registers a digest of each guest token. The relay never sees game keys.
    tokens = {i: secrets.token_bytes(16) for i in range(players)}
    room = hashlib.sha256(b"ghostrun room" + tokens[0]).hexdigest()[:32]
    for slot in range(players):
        folder = output / (f"guest-{slot}" if slot else "host")
        folder.mkdir()
        if relay:
            config = (f"[LAN]\nRelay={relay}\nRelayRoom={room}\n"
                      f"RelayToken={tokens[slot].hex()}\nSlot={slot}\n")
            if slot == 0:
                for i in range(1, players):
                    digest = hashlib.sha256(b"ghostrun slot" + tokens[i]).hexdigest()[:32]
                    config += f"RelayGuest{i}={digest}\n"
        else:
            config = f"[LAN]\nHost={ip}\nPort={port}\nSlot={slot}\n"
        for i, key in keys.items():
            if slot in (0, i):
                config += f"Key{i}={key}\n"
        for i, name in enumerate(names):
            config += f"Name{i}={name}\n"
        with (folder / "GhostRunLAN.ini").open("x", encoding="ascii") as f:
            f.write(config)
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", nargs="?", help="Host PC's private IPv4 address (LAN mode)")
    parser.add_argument("--players", type=int, default=2)
    parser.add_argument("--port", type=int, default=29570)
    parser.add_argument("--names", help="Comma-separated HUD names, host first, e.g. Jeff,Kacper")
    parser.add_argument("--relay", help="relay.py server as name:port, IPv4:port or [IPv6]:port")
    args = parser.parse_args()
    if bool(args.host) == bool(args.relay):
        parser.error("Give either the host's LAN address or --relay IPv4:port")
    names = [n.strip() for n in args.names.split(",")] if args.names else None
    check_names(names, args.players)
    folder = Path(__file__).resolve().parent / "rooms" / secrets.token_hex(5)
    print(create(args.host, args.players, args.port, folder, names, args.relay))
    print("Keep host private. Share each guest's file only with that guest.")
