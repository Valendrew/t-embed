# Set up Spotify on the T-Embed CC1101

Run these commands from the repository root.

The host tools target Linux with NetworkManager, Python 3.10+, Git, Docker, a browser and a USB data cable. Connect the computer to the same 2.4 GHz personal Wi-Fi network the board will use. Playback control requires Spotify Premium.

1. Create your own app in the [Spotify developer dashboard](https://developer.spotify.com/dashboard) with Web API access. Register the exact redirect URI `http://127.0.0.1:8888/callback`.
2. Build the firmware and authorize the board. Enter the app's client ID when prompted. The setup tool uses PKCE and does not need your client secret.

```sh
docker pull espressif/idf:v5.5.2
tools/build-board.sh
python3 tools/board.py login
```

3. Connect only the intended Espressif USB device. Check the staged credentials and identify the board. The identify command resets it.

```sh
python3 tools/board.py check
python3 tools/board.py identify
```

4. Confirm the board is a T-Embed CC1101 with an ESP32-S3 and 16 MB of flash. **Flashing replaces the bootloader, partition table and application. Back up any existing firmware you want to keep first.** The flash command makes no backup.

```sh
python3 tools/board.py flash
python3 tools/board.py setup
python3 tools/board.py status
```

Setup reads the current Wi-Fi network and passphrase from NetworkManager and sends them with the authorization over USB. To pin playlists, add up to eight `--favorite NAME PLAYLIST_URL` arguments to the setup command. A board with a valid saved configuration skips setup. To change accounts or Wi-Fi, erase the saved configuration from Settings and repeat login and setup.

## Credential storage

The board stores Wi-Fi credentials and the refresh token in unencrypted NVS. Use a trusted USB connection. The host stages the grant in `~/.config/t-embed-spotify-remote/board-pending.json` until setup succeeds. Keep this file private. The Settings erase operation is a logical deletion, not a secure wipe.

## Diagnostics

- `python3 tools/board.py library` checks device and library access and thumbnail decoding without starting playback.
- `python3 tools/board.py queue` reads the queue twice, first with a fresh connection and then allowing reuse. It does not change playback.
- `python3 tools/board.py logs` reads the most recent 768 events from RAM. Capture logs before resetting the board. Battery events show charge percentage and millivolts.

For Spotify API calls, the event before the request result shows the connection (`fresh`, `reused` or `reconnected`), milliseconds to the first response header (−1 if absent), and body bytes received. A `socket` event records the socket error and ESP-IDF error on failure. A `retry-get` event marks the single automatic retry on a new connection. Playback commands are never replayed.
