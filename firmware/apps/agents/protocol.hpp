#pragma once
#include "app.hpp"
#include "../../system/setup.hpp"
#include <cmath>

namespace dial::agents {
inline bool hexId(const std::string& value,size_t length) {
    return value.size()==length && value.find_first_not_of("0123456789abcdef")==std::string::npos;
}

// Only the two DNS labels of a workers.dev deployment. No ports, paths or userinfo.
inline bool cloudHost(const std::string& host) {
    auto dot=host.find('.');
    if (dot==std::string::npos || host.substr(dot+1).find('.')==std::string::npos) return false;
    auto end=host.find('.',dot+1);
    if (host.substr(end)!=".workers.dev") return false;
    for (auto label:{host.substr(0,dot),host.substr(dot+1,end-dot-1)})
        if (label.empty() || label.size()>63 || label.front()=='-' || label.back()=='-' ||
            label.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=std::string::npos) return false;
    return true;
}

// Accept only the flat, bounded Worker response. Limit nesting before recursive parsing.
constexpr size_t snapshotLimit=6144;
using Decode=bool (*)(Session&,const std::string&,const std::string&);
inline Snapshot parse(const std::string& body,uint64_t now,Decode decode=nullptr) {
    Snapshot invalid{Feed::Invalid,{},0};
    if (body.size()>snapshotLimit || body.find_first_of("\\")!=std::string::npos ||
        body.find('\0')!=std::string::npos || std::count(body.begin(),body.end(),'{')>17 ||
        std::count(body.begin(),body.end(),'[')>1) return invalid;
    Json doc(cJSON_ParseWithOpts(body.c_str(),nullptr,true),cJSON_Delete);
    auto obj=doc.get(), rows=field(obj,"sessions");
    auto status=text(obj,"status");
    if (!cJSON_IsArray(rows) || cJSON_GetArraySize(rows)>16) return invalid;
    if (status=="unknown" && !rows->child) return {Feed::Unknown,{},0};
    auto age=cJSON_GetNumberValue(field(obj,"ageMs"));
    if (!std::isfinite(age) || age<0 || (status!="online" && status!="stale")) return invalid;
    if (status=="stale" || age>=90000) return {Feed::Stale,{},0};
    Snapshot result{Feed::Online,{},now+90000-uint64_t(age)};
    for (auto item=rows->child;item;item=item->next) {
        auto id=text(item,"id"), agent=text(item,"agent"), value=text(item,"state");
        if (!hexId(id,16) || (agent!="codex" && agent!="claude")) return invalid;
        for (auto& row:result.rows) if (row.id==id) return invalid;
        State state;
        if (value=="attention") state=State::Attention;
        else if (value=="working") state=State::Working;
        else if (value=="finished") state=State::Finished;
        else if (value=="disconnected") state=State::Disconnected;
        else return invalid;
        result.rows.push_back({id,agent=="claude",state});
        if (decode && !decode(result.rows.back(),text(item,"box"),id+":"+agent+":"+value))
            return invalid;
    }
    return result;
}
}
