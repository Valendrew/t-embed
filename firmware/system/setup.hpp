#pragma once
#include "cJSON.h"
#include <cstring>
#include <memory>
#include <string>

namespace dial {
using Json=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
inline auto field(cJSON* obj,const char* key) { return cJSON_GetObjectItemCaseSensitive(obj,key); }
inline std::string text(cJSON* obj,const char* key) {
    auto s=cJSON_GetStringValue(field(obj,key));
    return s?s:"";
}
struct Credentials {
    std::string ssid,key;
    explicit Credentials(cJSON* obj):ssid(text(obj,"ssid")),key(text(obj,"key")) {}
    bool valid() const {
        return !ssid.empty() && ssid.size()<=32 && key.size()>=8 && key.size()<=63;
    }
};

inline bool replaceString(cJSON* obj,const char* name,const std::string& value) {
    Json item(cJSON_CreateString(value.c_str()),cJSON_Delete);
    if (!item || !cJSON_ReplaceItemInObjectCaseSensitive(obj,name,item.get())) return false;
    item.release();
    return true;
}

// Keep the boot reader's size limit even after a credential or token grows.
template<class Write> bool writeSetup(cJSON* obj,Write write) {
    std::unique_ptr<char,decltype(&cJSON_free)> data(cJSON_PrintUnformatted(obj),cJSON_free);
    if (!data) return false;
    auto size=std::strlen(data.get())+1;
    return size<8192 && write(data.get(),size);
}

// Only the serial/network worker mutates setup, including refresh token rotation.
// Test the candidate in RAM. The old object remains authoritative until commit.
template<class Join,class Save>
const char* changeWifi(Json& setup,const std::string& packet,Join join,Save save) {
    if (!setup) return "NO SETUP";
    if (packet.size()>768 || packet.find('\0')!=std::string::npos ||
        packet.find("\\u0000")!=std::string::npos) return "INVALID";
    Json input(cJSON_ParseWithOpts(packet.c_str(),nullptr,true),cJSON_Delete);
    Credentials next(input.get());
    if (!next.valid() || cJSON_GetArraySize(input.get())!=2) return "INVALID";
    Json candidate(cJSON_Duplicate(setup.get(),true),cJSON_Delete);
    if (!candidate || !replaceString(candidate.get(),"ssid",next.ssid) ||
        !replaceString(candidate.get(),"key",next.key)) return "SAVE FAILED";
    bool joined=join(next);
    if (joined && save(candidate.get())) {
        setup.swap(candidate);
        return "SAVED";
    }
    join(Credentials(setup.get()));
    return joined?"SAVE FAILED":"JOIN FAILED";
}
}
