#pragma once
#include "app.hpp"
#include <atomic>

namespace dial::agents {
inline std::atomic<bool> foreground{false};
bool receive(Snapshot& snapshot);
bool pair(const std::string& packet);
std::string service(unsigned generation,bool ready);
}
