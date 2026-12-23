# Desktop simulator

The simulator uses the same LVGL screens and controls as the firmware. It needs CMake 3.20+, a C++17 compiler, Git and SDL2 development headers. CMake downloads LVGL 9.3.0 on first configuration.

```sh
cmake -S . -B build
cmake --build build -j4
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests
./build/remote
```

Use Left and Right for the dial, Enter for a dial click and Space for the button. Hold for 600 ms to trigger a long press. Press I for idle, S for sleep and Esc to quit. No Spotify login is required.
