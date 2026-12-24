"""Private stdin to serial bridge. Do not echo arbitrary serial bytes."""
import re
import sys
import time

import serial


def logs(port):
    port.reset_input_buffer()
    port.write(b"\nLOG\n")
    start = time.monotonic()
    # Allow a busy device to finish its request, then require steady progress.
    end = start + 90
    idle = start + 30
    print("uptime_ms event value detail free_internal_bytes")
    while time.monotonic() < min(idle, end):
        line = port.readline().strip()
        if line == b"LOG END":
            return
        if re.fullmatch(rb"LOG [0-9]+ [a-z-]+ -?[0-9]+ -?[0-9]+ [0-9]+", line):
            idle = time.monotonic() + 5
            print(line[4:].decode())
    sys.exit("Incomplete USB log")


def memory(port):
    """Free memory, then one read-only relay request. Every value is a number."""
    port.reset_input_buffer()
    for command, labels in (
            (b"MEMORY", ("Internal free", "Lowest since boot", "Largest block", "External free",
                         "Unused stack: main", "Unused stack: network", "Unused stack: artwork")),
            (b"RELAY", ("Relay status", "Free before", "Largest block before", "Free during", "Free after"))):
        port.write(b"\n" + command + b"\n")
        end = time.monotonic() + 30
        while time.monotonic() < end:
            fields = port.readline().strip().split()
            if fields[:1] == [command] and len(fields) == len(labels) + 1 and \
                    all(re.fullmatch(rb"-?[0-9]+", value) for value in fields[1:]):
                for label, value in zip(labels, fields[1:]):
                    print(f"{label}: {int(value)}")
                break
        else:
            sys.exit("USB memory check timed out")
    if fields[1] != b"200":
        sys.exit("Relay request failed (0 means unpaired or offline)")


def queue_check(port):
    """Compare two read-only requests without printing playback data."""
    port.reset_input_buffer()
    for command in (b"QUEUE-FRESH", b"QUEUE"):
        port.write(b"\n" + command + b"\n")
        end = time.monotonic() + 30
        while time.monotonic() < end:
            line = port.readline().strip()
            if line.startswith(b"CHECK "):
                if not re.fullmatch(rb"CHECK 6 [0-9]+", line):
                    sys.exit("Queue read failed, check the board logs")
                print(command.decode(), "OK")
                break
        else:
            sys.exit("USB queue check timed out")


def library(port):
    port.reset_input_buffer()
    port.write(b"\nCHECK\n")
    end = time.monotonic() + 60
    failed = False
    for i, label in enumerate(["Devices", "Playlists including pins", "Liked", "Recent", "Thumbnail"], 1):
        while time.monotonic() < end:
            line = port.readline().strip()
            if not line.startswith(b"CHECK "):
                continue
            fields = line.split(maxsplit=2)
            if len(fields)!=3 or fields[1]!=str(i).encode():
                sys.exit(f"{label} read failed")
            if i == 5 and fields[2].isdigit():
                print("Thumbnail decoded" if fields[2] == b"1" else "No sample thumbnail", flush=True)
            elif fields[2].isdigit():
                print(f"{label}: {int(fields[2])} selectable", flush=True)
            else:
                failed = True
                reason = fields[2].decode(errors="replace")
                safe = {"Request timed out", "Thumbnail failed", "Spotify unreachable", "Response too large", "Invalid response",
                        "Spotify denied access", "Spotify rate limit", "Login needs refresh",
                        "Waiting for Wi-Fi", "Invalid Spotify response", "Output unavailable"}
                print(f"{label}: {reason if reason in safe else 'request failed'}", flush=True)
            break
        else:
            sys.exit("USB check timed out")
    if failed:
        sys.exit("Some library requests failed")


def agents(port, packet):
    port.reset_input_buffer()
    port.write(b"\nAGENTS?\n")
    end = time.monotonic() + 20
    while time.monotonic() < end:
        if port.readline().strip() == b"AGENTS READY":
            break
    else:
        sys.exit("No Agents handshake. Check firmware and initial setup.")
    port.write(b"AGENTS " + packet)
    port.flush()
    end = time.monotonic() + 20
    while time.monotonic() < end:
        line = port.readline().strip()
        if line == b"AGENTS OK" and packet in (b"CLEAR\n", b"FORGET\n"):
            return
        if line in (b"AGENTS INVALID", b"AGENTS FAILED"):
            sys.exit("Agents pairing or HTTPS read failed.")
        if line.startswith(b"AGENTS ONLINE ") and line[14:].isdigit() and len(line) <= 16:
            print(f"Board HTTPS read succeeded. Sessions: {int(line[14:])}")
            return
    sys.exit("Agents pairing timed out.")


def wifi(port, packet):
    port.reset_input_buffer()
    port.write(b"\nWIFI?\n")
    end = time.monotonic() + 30
    while time.monotonic() < end:
        line = port.readline().strip()
        if line == b"WIFI NO SETUP":
            sys.exit("Complete initial board setup first.")
        if line == b"WIFI READY":
            break
    else:
        sys.exit("No Wi-Fi handshake. Check USB and firmware version.")
    port.write(b"WIFI " + packet)
    port.flush()
    end = time.monotonic() + 60
    while time.monotonic() < end:
        line = port.readline().strip()
        if line == b"WIFI SAVED":
            print("Wi-Fi connected and saved.")
            return
        if line in (b"WIFI INVALID", b"WIFI JOIN FAILED", b"WIFI SAVE FAILED"):
            sys.exit("Wi-Fi update failed. Check the network and retry over USB.")
    sys.exit("Wi-Fi update unconfirmed. Check board status.")


def run(port, packet):
    if not packet:
        port.reset_input_buffer()
        port.write(b"\nSTATUS\n")
    if packet:
        port.reset_input_buffer()
        port.write(b"\nHELLO\n")
        end = time.monotonic() + 6
        while time.monotonic() < end:
            if port.readline().strip() == b"SPOTIFY-REMOTE-2":
                port.write(packet)
                port.flush()
                break
        else:
            sys.exit("No setup handshake. Restart the board and retry setup.")
    ready = {b"REMOTE Active", b"REMOTE Idle", b"REMOTE Choose playback device",
             b"REMOTE Output unavailable", b"REMOTE Choose active device"}
    waiting = {b"REMOTE Saved", b"REMOTE Connecting Wi-Fi", b"REMOTE Waiting for Wi-Fi",
               b"REMOTE Syncing clock"}
    errors = {b"REMOTE USB setup required", b"REMOTE Login expired - USB setup",
              b"REMOTE Spotify unreachable", b"REMOTE Spotify rate limit", b"REMOTE Request timed out"}
    end = time.monotonic() + 90
    while time.monotonic() < end:
        line = port.readline().strip()
        if line.startswith(b"REMOTE "):
            if line in ready or line in waiting or line in errors:
                print(line.decode(), flush=True)
            if line in ready:
                return
            if line not in waiting:
                sys.exit("Remote reported a problem.")
    sys.exit("No confirmed Spotify state from the board.")


if __name__ == "__main__":
    with serial.Serial("/dev/remote", 115200, timeout=1, write_timeout=4) as port:
        if sys.argv[1] == "agents":
            agents(port, sys.stdin.buffer.readline())
        elif sys.argv[1] == "wifi":
            wifi(port, sys.stdin.buffer.readline())
        elif sys.argv[1] == "logs":
            logs(port)
        elif sys.argv[1] == "memory":
            memory(port)
        elif sys.argv[1] == "queue":
            queue_check(port)
        elif sys.argv[1] == "library":
            library(port)
        else:
            run(port, sys.stdin.buffer.readline() if sys.argv[1] == "setup" else b"")
