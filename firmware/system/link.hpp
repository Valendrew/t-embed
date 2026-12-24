#pragma once
#include <atomic>

namespace dial {
enum class Link { Unconfigured, Offline, Connecting, Online };
inline std::atomic<Link> linkState{Link::Unconfigured};
// Smoothed RSSI in dBm. Zero means no reading.
inline std::atomic<int> linkSignal{0}, linkChannel{0};
inline int signalLevel(int dbm) {
    return dbm>=0?0:dbm>=-60?4:dbm>=-67?3:dbm>=-75?2:1;
}
inline const char* signalLabel(int dbm) {
    constexpr const char* labels[]={"No reading","Weak","Fair","Good","Strong"};
    return labels[signalLevel(dbm)];
}
inline int smoothSignal(int previous,int dbm) {
    return previous<0?(3*previous+dbm-2)/4:dbm;
}
}
