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
constexpr unsigned reconnect=5000, authRetry=15000, artworkRetry=30000;

inline bool retryRead(bool reused, int status, uint64_t elapsed, bool waiting) {
    // Only a quick failure on an existing socket merits an immediate second GET.
    return reused && !waiting && elapsed<1000 && (status==-1 || status==0);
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
