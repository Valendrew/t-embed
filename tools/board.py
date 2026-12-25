#!/usr/bin/env python3
"""Build output deployment and persistent USB setup for a T-Embed CC1101."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

import re
import time
import urllib.request
from spotify_auth import CheckError, STATE, SCOPES, authorize, save_login, send

STAGED = STATE / "board-pending.json"
BOARD_SCOPES = SCOPES + " playlist-read-private playlist-read-collaborative user-library-read user-read-recently-played"


def board_login():
    client = input("Spotify app client ID: ").strip()
    data = authorize(client, BOARD_SCOPES)
    if not data["refresh_token"] or set(BOARD_SCOPES.split()) - set(data["scope"].split()):
        raise CheckError("incomplete board authorization")
    save_login(dict(client=client, refresh=data["refresh_token"], authorized=int(time.time())), STAGED)
    print("Board authorization saved temporarily. Checking read access.")
    for route in ("playlists", "tracks", "player/recently-played"):
        req = urllib.request.Request("https://api.spotify.com/v1/me/" + route + "?limit=20",
                                     headers={"Authorization": "Bearer " + data["access_token"]})
        status, reply, headers = send(req)
        if status == 429:
            raise CheckError(f"rate limited, wait {headers.get('Retry-After', '?')} seconds")
        if status != 200 or not isinstance(reply, dict):
            raise CheckError(f"{route} returned HTTP {status}")
        items = reply.get("items", [])
        print(f"{route} HTTP 200, {len(items)} items, {len(json.dumps(reply).encode())} bytes")


ROOT = Path(__file__).resolve().parents[1]
IMAGE = "espressif/idf:v5.5.2"


def favorites(entries):
    pins = []
    for name, link in entries or []:
        match = re.fullmatch(r"(?:spotify:playlist:|https://open\.spotify\.com/playlist/)([a-zA-Z0-9]{22})(?:\?.*)?", link)
        if not match or not name.strip() or len(name)>64 or len(pins)>=8:
            raise CheckError("provide up to eight named Spotify playlist links")
        pins.append(dict(name=name, uri="spotify:playlist:" + match[1]))
    return pins


def current_wifi():
    def nm(*args):
        return subprocess.check_output(["nmcli", "--escape", "no", *args],
                                       text=True, stderr=subprocess.DEVNULL).removesuffix("\n")

    rows = nm("-g", "UUID,TYPE", "connection", "show", "--active").splitlines()
    ids = [row.split(":")[0] for row in rows if row.endswith(":802-11-wireless")]
    if len(ids) != 1:
        raise CheckError("expected one active Wi-Fi connection")
    ssid = nm("-g", "802-11-wireless.ssid", "connection", "show", ids[0])
    key = nm("--show-secrets", "-g", "802-11-wireless-security.psk", "connection", "show", ids[0])
    if not 1 <= len(ssid.encode()) <= 32 or not 1 <= len(key.encode()) <= 63 or key == "--":
        raise CheckError("current Wi-Fi passphrase unavailable or unsupported")
    return dict(ssid=ssid, key=key)


def wifi_packet():
    network = current_wifi()
    if len(network["key"].encode()) < 8 or any("\x00" in v for v in network.values()):
        raise CheckError("unsupported personal Wi-Fi credentials")
    return json.dumps(network, ensure_ascii=False).encode() + b"\n"


def credentials(entries=None):
    network = current_wifi()
    login = json.loads(STAGED.read_text())
    packet = json.dumps(dict(**network, favorites=favorites(entries), **login), ensure_ascii=False).encode()
    if not login.get("refresh") or len(packet) >= 8192:
        raise CheckError("invalid setup packet")
    return packet + b"\n"


def port():
    found = list(Path("/dev/serial/by-id").glob("usb-Espressif_USB_JTAG_serial_debug_unit_*-if00"))
    if len(found) != 1:
        raise CheckError("expected exactly one Espressif USB serial device")
    return found[0].resolve()


def docker(device):
    return ["docker", "run", "--rm", "-i", "--network", "none",
            "--device", f"{device}:/dev/remote", "--cap-drop=ALL",
            "--security-opt", "no-new-privileges"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["login", "check", "identify", "flash", "setup", "wifi", "agents", "status", "library", "queue", "memory", "sleep", "sleep-test", "logs"])
    parser.add_argument("--favorite", nargs=2, action="append", metavar=("NAME","PLAYLIST_URL"))
    args = parser.parse_args()
    if args.action == "login":
        board_login()
        return
    device = port()
    if args.action == "check":
        credentials()
        print("USB device found. Wi-Fi and staged board authorization available.")
    elif args.action == "identify":
        subprocess.run(docker(device) + [IMAGE, "esptool.py", "--before", "usb_reset", "--chip", "esp32s3",
                       "--port", "/dev/remote", "flash_id"], check=True)
    elif args.action == "flash":
        build = ROOT / "firmware/build"
        if not (build / "t_embed.bin").is_file():
            raise CheckError("build the firmware first")
        subprocess.run(docker(device) + ["-v", f"{build}:/out:ro", "-w", "/out", IMAGE,
                       "esptool.py", "--before", "usb_reset", "--chip", "esp32s3", "--port", "/dev/remote",
                       "--baud", "460800", "write_flash", "@flash_args"], check=True)
    else:
        packet = b""
        if args.action == "setup":
            packet = credentials(args.favorite)
        elif args.action == "agents":
            packet = sys.stdin.buffer.readline(1026)
            if len(packet) > 1025 or not packet.endswith(b"\n"):
                raise CheckError("invalid pairing packet")
        elif args.action == "wifi":
            packet = wifi_packet()
        subprocess.run(docker(device) + ["-v", f"{ROOT}/tools/board_serial.py:/usb.py:ro",
                       IMAGE, "python", "/usb.py", args.action], input=packet, check=True)
        if args.action == "sleep-test":
            # Light sleep for 20 s, then deep sleep for 10 s. USB drops out until the restart.
            print("Sleep test started. Reading the result in 45 seconds.", flush=True)
            time.sleep(45)
            subprocess.run(docker(port()) + ["-v", f"{ROOT}/tools/board_serial.py:/usb.py:ro",
                           IMAGE, "python", "/usb.py", "sleep"], check=True)
        if args.action == "setup":
            STAGED.unlink(missing_ok=True)


if __name__ == "__main__":
    try:
        main()
    except (UnicodeError, subprocess.CalledProcessError, OSError):
        sys.exit("Board operation failed. Check USB, Docker and NetworkManager.")
    except CheckError as exc:
        sys.exit(f"Board operation failed: {exc}")
