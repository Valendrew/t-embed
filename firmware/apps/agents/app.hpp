#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace dial::agents {
enum class State { Attention, Working, Finished, Disconnected, Idle };
enum class Feed { Unpaired, Connecting, Unknown, Online, Stale, Unreachable, Denied, Invalid };
enum class View { Face, List, Detail };
struct Session {
    std::string id;
    bool claude;
    State state;
    std::string title{}, project{}, model{};
    int minutes=-1;
    const char* name() const { return claude?"Claude":"Codex"; }
};
struct Snapshot {
    Feed feed=Feed::Unpaired;
    std::vector<Session> rows;
    uint64_t expires=0;
};
// Written by the network task only.
struct Schedule {
    uint64_t next=0;
    unsigned failures=0;
    void finish(bool success,bool quiet,uint64_t now) {
        failures=success?0:std::min(4U,failures+1);
        next=now+(success?(quiet?10000:2000):(2000U<<failures));
    }
};
struct Monitor {
    Snapshot data;
    bool missed=false; // The latest read failed. Rows stay valid until they expire.
    View view=View::Face;
    int index=0;
    Feed status(bool online,uint64_t now) const {
        if (data.feed==Feed::Unpaired) return Feed::Unpaired;
        if (!online) return Feed::Unreachable;
        if (data.feed!=Feed::Online || now<data.expires) return data.feed;
        return missed?Feed::Unreachable:Feed::Stale;
    }
    // Do not greet the user with a failure from the last visit.
    void open(uint64_t now) {
        if (data.feed==Feed::Unreachable || (data.feed==Feed::Online && now>=data.expires))
            update({Feed::Connecting,{},0});
        missed=false;
    }
    void update(Snapshot next) {
        missed=next.feed==Feed::Unreachable;
        if (missed && data.feed==Feed::Online) return;
        auto id=data.rows.empty()?std::string{}:data.rows[index].id;
        data=std::move(next);
        index=0;
        for (auto& row:data.rows) {
            if (row.id==id) return;
            ++index;
        }
        index=0;
        if (view==View::Detail) view=View::List;
        if (data.rows.empty()) view=View::Face;
    }
    State summary() const {
        State best=State::Idle;
        for (auto& row:data.rows) best=std::min(best,row.state);
        return best;
    }
    void turn(int n) {
        if (view==View::List && !data.rows.empty())
            index=std::clamp(index+n,0,int(data.rows.size())-1);
    }
    void select(bool back) {
        if (view==View::Detail) view=View::List;
        else if (view==View::List) view=back?View::Face:View::Detail;
        else if (!data.rows.empty()) { index=0; view=View::List; }
    }
};
}
