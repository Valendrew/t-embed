#pragma once
#include "../firmware/apps/agents/app.hpp"

inline dial::agents::Snapshot exampleAgents(int example) {
    using namespace dial::agents;
    Snapshot result{Feed::Online,{},UINT64_MAX};
    if (example==0) return result;
    result.rows={{"e2453d16abb001ea",false,State::Working,"Review session metadata and long names","t-embed","gpt-5.5",12},
                 {"ad3591fd6bbf8210",true,State::Finished,"Spanish vocabulary","spanish-learning","claude-haiku",3},
                 {"8b7ade24ac589fd2",false,State::Disconnected,"CV optimization","resume-portfolio","gpt-5.5",24}};
    if (example==1) result.rows.insert(result.rows.begin(),{"ff081abcd530f182",false,State::Attention,"Agents monitoring","t-embed","gpt-5.5",12});
    if (example==3) result.rows.erase(result.rows.begin());
    if (example==4) result.feed=Feed::Stale;
    if (example==5) result.feed=Feed::Unreachable;
    if (example==6) result={};
    return result;
}
