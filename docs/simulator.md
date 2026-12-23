# Desktop simulator

The simulator uses the same LVGL screens and controls as the firmware. It needs CMake 3.20+, a C++17 compiler, Git and SDL2 development headers. CMake downloads LVGL 9.3.0 on first configuration.

```sh
cmake -S . -B build
cmake --build build -j4
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests
./build/remote
```

Use Left and Right for the dial, Enter for a dial click and Space for the button. Release after 600 ms for a long press. Hold Enter for 1.5 seconds to open Apps. Select Settings to cycle the timeout or view Wi-Fi instructions. The simulator keeps changes only until exit. Press I for idle, S for sleep and Esc to quit. No Spotify login is required.

Run `tools/test-wifi.sh` with the board build image installed to test setup updates and recovery offline against ESP-IDF’s cJSON library.

Press 0–6 to open Agents with sample data. The keys show idle, attention, working, finished, stale, unreachable and unpaired states in order. Press Enter to open sessions, turn with Left and Right, then press Enter for details. Space goes back. The simulator makes no network requests.
