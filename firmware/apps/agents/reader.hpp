#pragma once
#include "app.hpp"
#include "../systems/app.hpp"
#include <atomic>
#include "nvs.h"

namespace dial::agents {
inline std::atomic<bool> foreground{false};
inline std::atomic<bool> systemsVisible{false};
bool receive(systems::Data& data);
bool receive(Snapshot& snapshot);
void restore(nvs_handle_t store);
bool pair(const std::string& packet);
std::string service(unsigned generation,bool ready);
}
