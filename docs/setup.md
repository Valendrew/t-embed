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

Setup reads the current Wi-Fi network and passphrase from NetworkManager and sends them with the authorization over USB. To pin playlists, add up to eight `--favorite NAME PLAYLIST_URL` arguments to the setup command. A board with a valid saved configuration skips setup. Changing accounts requires erasing the saved configuration from Spotify settings and repeating login and setup.

## Check Wi-Fi

The bars at the top right show the signal: four from -60 dBm, three from -67, two from -75 and one orange bar below that. A cross means the board has no Wi-Fi. Settings → Wi-Fi shows the dBm value, range and channel. If Agents says Relay offline while the bars look fine, the problem is not the signal. Run `python3 tools/board.py logs` and look for `relay` (HTTP status or negative ESP-IDF error, then milliseconds), `rssi`, `wifi-down` (disconnect reason) and `largest-block` (free internal memory in bytes). `python3 tools/board.py memory` reports free memory and makes one read-only relay request.

## Change Wi-Fi only

On a configured board, hold the dial for 1.5 seconds and choose Settings → Wi-Fi for instructions. This works while offline. Connect the board by USB and join the desired 2.4 GHz personal network on the Linux computer. From the repository root run

```sh
python3 tools/board.py wifi
```

The command reads the single active Wi-Fi profile from NetworkManager. It needs a saved passphrase of 8–63 bytes. It does not read or remove a staged Spotify grant. The board tests the connection in RAM and saves it after receiving an IP address. This checks local connectivity only. Allow up to a minute while the board tries to join and, on failure, reconnects to its previous network. If the result is uncertain, check Settings or run `python3 tools/board.py status`. You can retry over USB even if the previous network is unavailable. Only one network is saved. The Spotify login and pinned playlists stay in place.

## Credential storage

The board stores Wi-Fi credentials and the refresh token in unencrypted NVS. Use a trusted USB connection. The host stages the grant in `~/.config/t-embed-spotify-remote/board-pending.json` until setup succeeds. Keep this file private. The Spotify settings erase operation is a logical deletion, not a secure wipe.

## Diagnostics

- `python3 tools/board.py library` checks device and library access and thumbnail decoding without starting playback.
- `python3 tools/board.py queue` reads the queue twice, first with a fresh connection and then allowing reuse. It does not change playback.
- `python3 tools/board.py logs` reads the most recent 2048 events from RAM. Capture logs before resetting the board or leaving it untouched on battery for two hours: a reset and deep sleep both clear them. Battery events show charge percentage and millivolts.
- `python3 tools/board.py sleep` shows how the last light and deep sleeps went: time asleep, wake-ups by cause, what ended them and the battery before and after. The report survives deep sleep and a USB reset. Lock and mode totals start again at each boot.
- `python3 tools/board.py sleep-test` runs both modes with the board plugged in, 20 seconds of light sleep and 10 of deep sleep, then prints the report. USB disconnects and the board restarts during the test.

### Sleep

On battery, the board light sleeps while the screen is off. Wi-Fi stays connected, and frequent short Wi-Fi wake-ups are normal. After two hours without input it goes into deep sleep, which turns Wi-Fi off. Turning or pressing the dial or pressing the button wakes it, and that first gesture does nothing else. From deep sleep the board restarts, so Spotify takes about 5–6 seconds. The board never sleeps with the timeout set to Off or while connected to a computer. It cannot notice a USB cable during deep sleep, so turn the dial after plugging in.

### Request events

For Spotify API calls, the event before the request result shows the connection (`fresh`, `reused` or `reconnected`), milliseconds to the first response header (−1 if absent), and body bytes received. A `socket` event records the socket error and ESP-IDF error on failure. A `retry-get` event marks the single automatic retry on a new connection. Playback commands are never replayed.
