#pragma once
#include "app.hpp"
namespace dial {
inline Player demo() {
    Player p;
    p.active=p.playing=true;
    p.id="home"; p.name="Living room"; p.title="Night Ferry"; p.artist="The Glass Pines"; p.album="Harbour Signals"; p.context="Playlist";
    p.repeat="off"; p.volume=12; p.duration=213000; p.progress=82000; p.track=3;
    return p;
}
inline void simulate(App& app,uint64_t now) {
    while (!app.jobs.empty()) {
        auto job=app.jobs.front(); app.jobs.pop_front();
        auto& p=app.player;
        switch (job.action) {
        case Action::Browse: {
            Listing list{job.serial,{},{},{}};
            if (job.page==Page::Devices) list.rows={{"Living room","home"},{"Studio TV","tv"}};
            else if (job.page==Page::Queue && p.active)
                list.rows={{p.title+"   /   "+p.artist,":current"},{"Paper Moons","spotify:track:one"},
                           {"Northbound","spotify:track:two"},{"Saltwater","spotify:track:three"}};
            else if (job.page==Page::Queue) list.rows.clear();
            else if (job.page==Page::Playlists) list.rows={{"Quiet Keys","spotify:playlist:quiet"},
                {"Evening mix","spotify:playlist:evening"},{"Morning mix","spotify:playlist:morning"}};
            else if (job.page==Page::Collections) {
                for (auto name : {"Quiet Keys","Harbour Signals","Evening mix"}) {
                    Row row{name,name==string("Harbour Signals")?"spotify:album:harbour":"spotify:playlist:"+string(name==string("Quiet Keys")?"quiet":"evening")};
                    row.context=row.key; row.title="Night Ferry"; row.track="spotify:track:ferry";
                    row.fetched=true; row.art=app.cover;
                    list.rows.push_back(row);
                }
            }
            else list.rows={{"Night Ferry  /  The Glass Pines","spotify:track:ferry"},{"Low Tide","spotify:track:lowtide"},
                {"Lanterns","spotify:track:lanterns"}};
            if (job.page==Page::History) {
                for (auto& row:list.rows) {
                    row.track=row.key; row.title=row.label.substr(0,row.label.find("  /"));
                    row.album="Harbour Signals"; row.artist="The Glass Pines"; row.played="01 Jan 2025  10:00";
                }
                list.rows.front().context="spotify:playlist:quiet";
            }
            app.result(list,now); break;
        }
        case Action::Start:
        case Action::Resume:
            p.id=job.id; p.active=true; p.playing=true; p.name=job.id=="tv"?"Studio TV":"Living room";
            p.title="Night Ferry"; p.completed=job.serial; app.update(p); break;
        case Action::Play: p.playing=p.active=true; if (!job.content.empty()) p.title="Coast Road"; break;
        case Action::Pause: p.playing=false; break;
        case Action::Transfer: p.id=job.id; p.active=true; p.name=job.id=="tv"?"Studio TV":"Living room"; p.volume=job.id=="tv"?-1:12; break;
        case Action::Next: p.title="Low Tide"; break;
        case Action::Previous: p.title="Night Ferry"; break;
        case Action::Volume: p.volume=job.value; break;
        case Action::Erase: p={}; p.issue="USB setup required"; break;
        default: break;
        }
        p.sampled=now;
    }
}
}
