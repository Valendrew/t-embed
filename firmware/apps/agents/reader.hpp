#pragma once
#include "app.hpp"
#include "../systems/app.hpp"
#include <atomic>
#include "nvs.h"

namespace dial::agents {
inline std::atomic<bool> foreground{false};
inline std::atomic<bool> systemsVisible{false};
// Counts openings, so one that happens during a blocking request is not lost.
inline std::atomic<unsigned> opened{0};
bool receive(systems::Data& data);
bool receive(Snapshot& snapshot);
void restore(nvs_handle_t store);
bool pair(const std::string& packet);
// Read-only relay request. Reports status and free internal memory around it.
std::string check();
std::string service(unsigned generation,bool ready);
}
