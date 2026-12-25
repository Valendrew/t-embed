#pragma once
#include <cstdint>
#include <string>

namespace dial {
// All durations are in milliseconds. Use monotonic time for deadlines.
namespace timing {
constexpr unsigned debounce=22, hold=600, volumeGroup=110;
constexpr unsigned skipBadge=650, volumeBar=1350, notice=3200, slowList=3000;
constexpr unsigned command=5000, browse=15000, listLimit=30000;
constexpr unsigned poll=4000, afterWrite=450, verify=1600, resumeLimit=20000;
constexpr unsigned keepAlive=4500, httpTimeout=5500, artworkTimeout=4000;
// Screen off: how often to look for a charger, retry lost Wi-Fi and log the battery.
constexpr unsigned asleepCheck=5000, asleepReconnect=300000, asleepBattery=1800000;
constexpr unsigned deepSleep=2*60*60*1000, testNap=20000, testDeep=10000;
constexpr unsigned reconnect=5000, authRetry=15000, artworkRetry=30000;

constexpr int transportError=-1, readTimeout=-4;
inline bool retryRead(bool get, int status, uint64_t now, uint64_t deadline, bool waiting) {
    // Reserve a full socket timeout without extending the original job deadline.
    return get && !waiting && (status==transportError || status==readTimeout || status==0)
        && deadline>now && deadline-now>=httpTimeout;
}
}

struct CoverCooldown {
    std::string url;
    uint64_t until=0;
    bool allows(const std::string& next,uint64_t now) const {
        return next!=url || now>=until;
    }
};
}
