#pragma once
#include "../agents/app.hpp"

namespace dial::systems {
struct Machine {
    int age=-1, cpu=-1, ram=-1, temp=-1, freeMiB=-1, up=-1, rx=-1, tx=-1;
    int battery=-1, charging=-1, power=-1, bot=-1, shutdown=0;
};
struct Data {
    agents::Feed feed=agents::Feed::Unpaired;
    uint64_t received=0;
    Machine hosts[2]{};
    int age(int index,uint64_t now) const {
        int base=hosts[index].age;
        return base<0?-1:base+int(now>received?(now-received)/1000:0);
    }
};
}
