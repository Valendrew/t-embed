#pragma once
#include <string>
#include "driver/gpio.h"

// Light sleep while the screen is off, deep sleep after a long idle, and proof of both.
namespace dial::power {
enum class End { None, Control, Charger, Timeout, Test };
// No default values: a constructor would erase the readings saved across deep sleep.
struct Battery { int percent, millivolts; };
struct Sensors {
    Battery (*battery)();
    int (*charger)(); // 1 with external power, 0 without, -1 if unknown.
};

// Call first at boot. Returns true if the dial or a button ended a deep sleep.
bool begin();
// Call once the display and the gauge work.
void ready(const Sensors& sensors);
// Blocks the main task until something ends the nap. The encoder must be stopped.
End nap(uint64_t lastInput,bool test);
// Restarts the chip on wake. A test wakes by itself after a few seconds.
void deepSleep(bool test);
// The USB self-test asks for one nap and one deep sleep while plugged in.
void requestTest();
bool testRequested();
std::string report();
}
