# T-Embed Spotify Remote

A handheld Spotify Connect remote for the [LilyGO T-Embed CC1101](https://github.com/Xinyuan-LilyGO/T-Embed-CC1101). The ESP32-S3 talks directly to Spotify over Wi-Fi. Music plays on the speaker, computer or phone you select. After USB setup, the computer can stay off.

![Player showing a sample track](docs/player.png) ![Main menu](docs/menu.png) ![Playback queue](docs/queue.png)

*Desktop simulator with fictional track data.*

## Controls

| Gesture | Player | Menu |
| --- | --- | --- |
| Turn the dial | Adjust volume in 2% steps when supported | Scroll |
| Click the dial | Play or pause, or choose an output when idle | Select |
| Hold the dial | Open the menu | Return to playback |
| Tap the button | Next track | Back |
| Hold the button | Previous track | Back |

The first gesture wakes a sleeping display. On battery, the screen turns off after 60 seconds by default. Change the timeout or switch between Classic and Artwork in Settings.

The remote follows the current session. When Spotify reports no session, choose an output and either ask Spotify to resume or pick music yourself. Resume depends on what Spotify can recover. If no outputs appear, open Spotify on the intended device and refresh.

Browse playlists, liked songs and recent tracks, albums or playlists. Queue shows upcoming tracks in playback order. Click an upcoming song to play it and return to the player. This starts the selected track individually and may change what plays next. Click NOW or the empty queue to refresh. The player checks Spotify every four seconds while awake, with separate checks after controls and backoff on network errors.

## Try it without hardware

The simulator uses the same LVGL screens and controls as the firmware. It needs CMake 3.20+, a C++17 compiler, Git and SDL2 development headers. CMake downloads LVGL 9.3.0 on first configuration.

```sh
cmake -S . -B build
cmake --build build -j4
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests
./build/remote
```

Use Left and Right for the dial, Enter for a dial click and Space for the button. Hold for 600 ms to trigger a long press. Press I for idle, S for sleep and Esc to quit. No Spotify login is required.

## Set up the board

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

**Credential storage:** The board stores Wi-Fi credentials and the refresh token in unencrypted NVS. Use a trusted USB connection. The host stages the grant in `~/.config/t-embed-spotify-remote/board-pending.json` until setup succeeds. Keep this file private. The Settings erase operation is a logical deletion, not a secure wipe.

## Diagnostics

- `python3 tools/board.py library` checks device and library access and thumbnail decoding without starting playback.
- `python3 tools/board.py queue` reads the queue twice, first with a fresh connection and then allowing reuse. It does not change playback.
- `python3 tools/board.py logs` reads the most recent 768 events from RAM. Capture logs before resetting the board. Battery events show charge percentage and millivolts.

For Spotify API calls, the event before the request result shows the connection (`fresh`, `reused` or `reconnected`), milliseconds to the first response header (−1 if absent), and body bytes received. A `socket` event records the socket error and ESP-IDF error on failure. A `retry-get` event marks the single automatic retry on a new connection. Playback commands are never replayed.

## Source

The shared controls and UI live in [src](src). Board drivers, Spotify requests and diagnostics live in [firmware/main](firmware/main). Generated fonts include [Liberation](src/fonts/LICENSE), [DejaVu](src/fonts/LICENSE-DejaVu) and [Noto](src/fonts/LICENSE-Noto) license notices.

## License

The original code is available under the [MIT License](LICENSE). Third-party fonts and libraries retain their own licenses. Spotify content, branding and API access are subject to [Spotify’s developer terms](https://developer.spotify.com/terms).

Independent project. No affiliation with Spotify or LilyGO.
