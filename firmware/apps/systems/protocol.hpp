#pragma once
#include "app.hpp"
#include "../../system/setup.hpp"
#include <cmath>

namespace dial::systems {
inline Data parse(const std::string& body,uint64_t now) {
    Data bad{agents::Feed::Invalid};
    if (body.size()>1024 || body.find_first_of("[\\")!=std::string::npos ||
        body.find('\0')!=std::string::npos || std::count(body.begin(),body.end(),'{')>3) return bad;
    Json doc(cJSON_ParseWithOpts(body.c_str(),nullptr,true),cJSON_Delete);
    if (!cJSON_IsObject(doc.get())) return bad;
    Data data{agents::Feed::Online,now};
    int count=0;
    for (int i=0;i<2;++i) {
        auto row=field(doc.get(),i?"pi":"pc");
        if (!row) continue;
        ++count;
        if (!cJSON_IsObject(row) || cJSON_GetArraySize(row)!=11) return bad;
        auto& m=data.hosts[i];
        bool ok=true;
        auto read=[&](const char* key,int max=1000000000,int min=-1) {
            double n=cJSON_GetNumberValue(field(row,key));
            if (!std::isfinite(n) || n<min || n>max || n!=std::floor(n)) { ok=false; return -1; }
            return int(n);
        };
        m.age=read("age",1000000000,0);
        m.cpu=read("cpu",100); m.ram=read("ram",100); m.temp=read("temp",150);
        m.freeMiB=read("freeMiB"); m.up=read("up");
        m.rx=read("rxKiB"); m.tx=read("txKiB"); m.shutdown=read("shutdown",1,0);
        if (i) { m.power=read("power",0xfffff); m.bot=read("bot",3); }
        else { m.battery=read("battery",100); m.charging=read("charging",1); }
        if (!ok) return bad;
    }
    return count==cJSON_GetArraySize(doc.get())?data:bad;
}
}
