#pragma once
#include <atomic>

namespace dial {
enum class Link { Unconfigured, Offline, Connecting, Online };
inline std::atomic<Link> linkState{Link::Unconfigured};
}
