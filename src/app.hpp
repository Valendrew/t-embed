#pragma once
#include "timing.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace dial {
using std::string;
enum class Page { Player, Menu, Devices, Playlists, Liked, Recent, Details, Settings, Queue, Confirm, Link, Choice, Music, Collections, History, Options, Info };
enum class Action { Refresh, Browse, Play, Pause, Next, Previous, Volume, Transfer, Erase, Start, Resume };
struct Cover;
struct Row {
    Row()=default;
    Row(string text,string value,bool available=true)
        :label(std::move(text)),key(std::move(value)),enabled(available) {}
    string label, key;
    bool enabled = true;
    string context, track, title, artist, album, played, image;
    std::shared_ptr<Cover> art;
    bool fetched=false;
};
struct Cover {
    string url;
    int side=64;
    std::vector<uint16_t> pixels;
};
// Missing observations are never evidence of stopped playback.
struct ResumeChecks {
    int idle=0, errors=0;
    uint64_t deadline=0;
    void begin(uint64_t now) { idle=errors=0; deadline=now+timing::resumeLimit; }
    bool interrupted(uint64_t now,bool unavailable) const { return unavailable || now>=deadline; }
    enum Result { Wait, Playing, Changed, Inactive, Unknown };
    Result observe(bool received,bool changed,bool playing) {
        if (!received) return ++errors>=3?Unknown:Wait;
        if (changed) return Changed;
        if (playing) return Playing;
        return ++idle>=3?Inactive:Wait;
    }
};
struct Player {
    string id, name, title, artist, album, context, repeat, issue;
    bool active=false, playing=false, shuffle=false, explicitTrack=false;
    int volume=-1, duration=0, progress=0, track=0, days=180;
    uint64_t sampled=0;
    unsigned completed=0, failedResume=0;
    bool offline=false, verifying=false;
    string trackID, image;
    int position(uint64_t now) const {
        uint64_t delta=playing && now>sampled?now-sampled:0;
        return int(std::clamp<int64_t>(int64_t(progress)+std::min<uint64_t>(delta,86400000),
                                       0,std::max(0,duration)));
    }
    void setPlaying(bool on,uint64_t now) {
        progress=position(now); sampled=now; playing=on;
    }
};
struct Job {
    Action action;
    string id;
    int value=0;
    string content;
    Page page=Page::Player;
    unsigned serial=0;
    uint64_t deadline=0;
    unsigned lifetime() const { return action==Action::Browse?timing::browse:timing::command; }
};
// Keep a fixed start-to-start cadence. Never catch up with a burst after a slow read.
inline uint64_t nextPlaybackPoll(uint64_t started,uint64_t finished) {
    constexpr uint64_t interval=timing::poll;
    return (finished-started>=interval?finished:started)+interval;
}
struct Listing {
    unsigned serial=0;
    std::vector<Row> rows;
    string next, error;
};
inline string minutes(int ms) {
    char out[24];
    snprintf(out,sizeof out,"%d:%02d",ms/60000,ms/1000%60);
    return out;
}
inline bool spotifyID(const string& s) {
    return !s.empty() && s.size()<128 &&
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.~")==string::npos;
}
inline bool musicURI(const string& uri, bool playlist) {
    string prefix = playlist ? "spotify:playlist:" : "spotify:track:";
    return uri.compare(0,prefix.size(),prefix)==0 && spotifyID(uri.substr(prefix.size()));
}
inline bool collectionURI(const string& uri) {
    return musicURI(uri,true) || (uri.compare(0,14,"spotify:album:")==0 && spotifyID(uri.substr(14)));
}
inline string contextBody(const string& uri,const string& track={}) {
    if (!collectionURI(uri) || (!track.empty() && !musicURI(track,false))) return {};
    string body="{\"context_uri\":\""+uri+"\"";
    if (!track.empty()) body+=",\"offset\":{\"uri\":\""+track+"\"},\"position_ms\":0";
    return body+"}";
}
inline string startBody(const std::vector<Row>& rows, int pos, bool playlist) {
    if (pos<0 || pos>=int(rows.size()) || !rows[pos].enabled || !musicURI(rows[pos].key,playlist)) return {};
    if (playlist) return "{\"context_uri\":\"" + rows[pos].key + "\"}";
    string result = "{\"uris\":[";
    for (int i=pos;i<int(rows.size());++i) {
        if (!rows[i].enabled || !musicURI(rows[i].key,false)) continue;
        if (i!=pos) result += ",";
        result += "\"" + rows[i].key + "\"";
    }
    return result + "]}";
}

class App {
    int menuPos=0, pending=-1;
    uint64_t sendAt=0, until=0;
    string pendingId, notice;
    unsigned serial=0, sequence=0, playSeq=0, volumeSeq=0;
    uint64_t gestureUntil=0, volumeUntil=0;
    string gesture;
    std::vector<string> cursors;
    void tell(const string& s, uint64_t now) { notice=s; until=now+timing::notice; }
    bool push(Job job, uint64_t now) {
        // A superseded browse or volume request has no side effects worth preserving.
        jobs.erase(std::remove_if(jobs.begin(),jobs.end(),[&](const Job& old){
            return (old.action==Action::Browse && (job.action==Action::Browse || !loading)) ||
                   (old.action==Action::Volume && (job.action==Action::Transfer ||
                     (job.action==Action::Volume && old.id==job.id)));
        }),jobs.end());
        if (jobs.size()>=6) { tell("Queue full",now); return false; }
        job.deadline=now+job.lifetime();
        if (job.action!=Action::Browse) job.serial=++sequence;
        switch (job.action) {
        case Action::Volume: volumeSeq=job.serial; player.volume=job.value; break;
        case Action::Pause:
        case Action::Play:
            playSeq=job.serial;
            player.setPlaying(job.action==Action::Play,now);
            break;
        case Action::Next:
        case Action::Previous:
            gesture=job.action==Action::Next?"NEXT":"PREV";
            gestureUntil=now+timing::skipBadge;
            break;
        default: break;
        }
        jobs.push_back(std::move(job));
        return true;
    }
    void flush(uint64_t now) {
        if (pending>=0 && pendingId==player.id && player.active && player.volume>=0)
            push({Action::Volume,pendingId,pending,{}},now);
        pending=-1;
    }
    void load(uint64_t now) {
        rows.clear(); next.clear(); index=0; loadAt=now;
        loading=push({Action::Browse,{},0,cursors.back(),page,++serial},now);
        if (!loading) rows={{"Retry   /   Queue full",":retry"}};
    }
    string target, chosenBody;
    unsigned waitingResume=0;
    Row selection;
    Page source=Page::History;
    std::vector<Row> saved;
    int savedIndex=0;
    void clearChoice() { target.clear(); targetName.clear(); chosenBody.clear(); waitingResume=0; }
    void browse(Page dest,uint64_t now) {
        page=dest; cursors={""}; load(now);
    }
    void recent() {
        page=Page::Recent; loading=false; ++serial; index=0;
        rows={{"Playlists & albums",{}},{"Tracks",{}}};
    }
    void music() {
        page=Page::Music; index=0;
        rows={{"Playlists",{}},{"Liked Songs",{}},{"Recently played",{}}};
    }
    void start(string body,uint64_t now) {
        if (body.empty()) return;
        if (target.empty() && !player.active) {
            chosenBody=body; browse(Page::Devices,now); return;
        }
        if (push({target.empty()?Action::Play:Action::Start,target.empty()?player.id:target,0,body},now)) home();
    }
    void options() {
        page=Page::Options; index=0; rows.clear();
        if (source==Page::Collections) {
            rows={{"Play",":all"},{"Play from "+selection.title,":from"}};
        } else {
            rows={{"Play track",":one"}};
            if (collectionURI(selection.context))
                rows.push_back({musicURI(selection.context,true)?"Play from playlist":"Play from album",":from"});
            rows.push_back({"Track details",":info"});
        }
    }
    void menu() {
        clearChoice(); saved.clear();
        page=Page::Menu; index=menuPos; loading=false; ++serial;
        rows={{"Playback device",{}},{"Playlists",{}},{"Liked Songs",{}},
              {"Recently played",{}},{"Track details",{}},{"Settings",{}},{"Queue",{}}};
    }
    void settings() {
        page=Page::Settings; index=0;
        rows={{"Refresh playback",{}},{string("Screen timeout   ")+timeoutLabel(),{}},
              {artworkView?"Player view   Artwork":"Player view   Classic",{}},
              {"Login   "+std::to_string(player.days)+" days",{}},{"Erase login & Wi-Fi",{}}};
    }
    void home() { clearChoice(); saved.clear(); page=Page::Player; index=0; loading=false; ++serial; }
public:
    Player player;
    Page page=Page::Player;
    bool loading=false, asleep=false, artworkView=false;
    uint64_t loadAt=0;
    unsigned expired=0;
    int timeoutIndex=2;
    string targetName;
    int timeoutSeconds() const {
        constexpr int values[]={15,30,60,120,300,0};
        return values[timeoutIndex];
    }
    string timeoutLabel() const {
        int n=timeoutSeconds();
        return !n?"Off":n<60?std::to_string(n)+" sec":std::to_string(n/60)+" min";
    }
    string heading() const {
        if (page==Page::Choice || page==Page::Music) return targetName;
        if (page==Page::Options && source==Page::Collections) return selection.label;
        if (page==Page::Options || page==Page::Info) return selection.title;
        return {};
    }
    int first() const { return std::max(0,std::min(index-1,int(rows.size())-3)); }
    Row* visibleMetadata() {
        if (page!=Page::Collections && page!=Page::Info) return nullptr;
        for (int i=first();i<int(rows.size()) && i<first()+3;++i)
            if (!rows[i].fetched && (collectionURI(rows[i].context) || !rows[i].image.empty())) return &rows[i];
        return nullptr;
    }
    void metadata(const Row& meta) {
        // A submenu can open while another visible row is still loading.
        for (auto list:{&rows,&saved}) {
            for (auto& row:*list) if (row.key==meta.key && row.fetched) {
                if (collectionURI(row.context)) {
                    row.label=meta.label; row.enabled=meta.enabled;
                }
                row.art=meta.art;
            }
        }
    }
    int index=0, battery=-1;
    string clock, next;
    std::shared_ptr<Cover> cover;
    std::vector<Row> rows;
    std::deque<Job> jobs;
    bool adjusting(uint64_t now) const { return now<volumeUntil; }
    string badge(uint64_t now) const {
        if (now<gestureUntil) return gesture;
        return player.playing?"PLAY":player.active?"PAUSE":"IDLE";
    }
    int volume() const { return pending<0 ? player.volume : pending; }
    string status(uint64_t now) const {
        if (waitingResume && !player.offline) return "Checking playback...";
        if (now<until) return notice;
        if (!player.issue.empty()) return player.issue;
        if (player.days<=14) return "Login expires in "+std::to_string(player.days)+" days";
        return {};
    }
    void update(Player p) {
        if (p.id!=player.id) {
            pending=-1; playSeq=volumeSeq=0; volumeUntil=gestureUntil=0;
        } else {
            if (playSeq && p.completed<playSeq) {
                p.playing=player.playing; p.progress=player.progress; p.sampled=player.sampled;
            } else playSeq=0;
            if (volumeSeq && p.completed<volumeSeq && p.active) p.volume=player.volume;
            else volumeSeq=0;
        }
        if (!p.active || p.volume<0) pending=-1;
        player=std::move(p);
        if (waitingResume && player.completed>=waitingResume && !player.verifying && player.failedResume!=waitingResume)
            clearChoice();
        if (waitingResume && player.failedResume==waitingResume) {
            waitingResume=0; music();
        }
        if (player.active && page==Page::Player && waitingResume && player.playing) clearChoice();
        if (player.active && (page==Page::Choice || (page==Page::Music && player.playing) ||
            (page==Page::Devices && !loading && !rows.empty() && rows[0].key==":empty"))) home();
        if (cover && cover->url!=player.image) cover.reset();
        if (page==Page::Link && player.trackID.empty()) page=Page::Details;
        if (page==Page::Details || page==Page::Link) {
            rows[0].key=player.title; rows[1].key=player.artist; rows[2].key=player.album;
            rows[4].key=player.context;
            rows[5].key=string(player.shuffle?"On":"Off")+" / "+player.repeat;
            rows[6].key=std::to_string(player.track)+(player.explicitTrack?"   Explicit":"");
            rows[7].key=player.name;
        }
    }
    void result(Listing list,uint64_t now) {
        if (!loading || list.serial!=serial) return;
        // A reply may be delivered before tick() runs on the same frame.
        if (now-loadAt>=timing::listLimit) {
            ++expired;
            list={serial,{},{},"Request timed out"};
        }
        loading=false; rows=std::move(list.rows); next=std::move(list.next);
        if (!list.error.empty()) { tell(list.error,now); rows={{"Retry   /   "+list.error,":retry"}}; }
        if (page==Page::Queue && list.error.empty()) {
            if (rows.empty() || (rows.size()==1 && rows.front().key==":current"))
                rows.push_back({"Nothing queued",":empty"});
        }
        if (rows.empty() && page==Page::Devices)
            rows={{"No devices available",":empty",false},{"Open Spotify on a device",{},false},{"Retry",":retry"}};
        if (rows.empty()) rows={{"No items",{},false}};
        if (!next.empty()) rows.push_back({"Next page",":next"});
        if (cursors.size()>1) rows.push_back({"Previous page",":prev"});
        index=0;
        if (page==Page::Devices)
            for (int i=0;i<int(rows.size());++i) if (rows[i].key==player.id && rows[i].enabled) index=i;
    }
    void tick(uint64_t now) {
        if (pending>=0 && now>=sendAt) flush(now);
        // A blocked worker must not leave the selector on Loading indefinitely.
        if (loading && now-loadAt>=timing::listLimit) {
            result({serial,{},{},{}},now);
            ++serial;
        }
        while (!jobs.empty() && (jobs.front().deadline<now ||
              (jobs.front().action==Action::Browse && jobs.front().serial!=serial))) {
            auto job=std::move(jobs.front()); jobs.pop_front();
            if (job.deadline<now) ++expired;
            if (job.action==Action::Browse) result({job.serial,{},{},"Request timed out"},now);
            else {
                if (job.action==Action::Resume) clearChoice();
                if (job.serial==volumeSeq) volumeSeq=0;
                if (job.serial==playSeq) playSeq=0;
                tell("Press expired",now);
            }
        }
    }
    void wake() {
        asleep=false;
        if (!waitingResume) home();
    }
    void turn(int steps,uint64_t now) {
        if (asleep) { wake(); return; }
        if (page!=Page::Player) {
            if (!rows.empty()) index=std::clamp(index+steps,0,int(rows.size())-1);
        } else if (!player.active) tell("Nothing playing",now);
        else if (volume()<0) tell("Volume unavailable",now);
        else {
            pendingId=player.id;
            pending=std::clamp(volume()+steps*2,0,100);
            sendAt=now+timing::volumeGroup; volumeUntil=now+timing::volumeBar;
        }
    }
    void button(bool held,uint64_t now) {
        if (asleep) { wake(); return; }
        if (page==Page::Player) {
            if (!player.active) tell("Nothing playing",now);
            else push({held?Action::Previous:Action::Next,player.id,0,{}},now);
        } else if (page==Page::Menu) home();
        else if (page==Page::Confirm) settings();
        else if (page==Page::Info) options();
        else if (page==Page::Options) { page=source; rows=std::move(saved); index=savedIndex; }
        else if (page==Page::History || page==Page::Collections) recent();
        else if (page==Page::Link) page=Page::Details;
        else menu();
    }
    void knob(bool held,uint64_t now) {
        if (asleep) { wake(); return; }
        if (held) {
            if (page==Page::Player) { flush(now); menu(); }
            else home();
            return;
        }
        if (page==Page::Player) {
            if (waitingResume && !player.offline) return;
            if (player.offline) { push({Action::Refresh,{},0,{}},now); return; }
            if (!player.active || player.id.empty()) { menuPos=0; menu(); knob(false,now); return; }
            push({player.playing?Action::Pause:Action::Play,player.id,0,{}},now);
            return;
        }
        if (loading || index>=int(rows.size()) || !rows[index].enabled) return;
        if (page==Page::Choice) {
            if (index==1) music();
            else if (push({Action::Resume,target,0,{}},now)) {
                waitingResume=sequence; page=Page::Player; index=0;
                until=0;
            }
            return;
        }
        if (page==Page::Music) { ++index; page=Page::Menu; }
        if (page==Page::Menu) {
            menuPos=index;
            page=Page(int(Page::Devices)+index);
            index=0;
            if (page==Page::Recent) recent();
            else if (page==Page::Settings) settings();
            else if (page==Page::Details) {
                rows={{"Title",player.title},{"Artists",player.artist},{"Album",player.album},
                      {"Playback",{}},{"Source",player.context},{"Shuffle / repeat",
                      string(player.shuffle?"On":"Off")+" / "+player.repeat},
                      {"Track",std::to_string(player.track)+(player.explicitTrack?"   Explicit":"")},
                      {"Output",player.name}};
            } else { cursors={""}; load(now); }
        } else if (page==Page::Settings) {
            if (index==0) { push({Action::Refresh,{},0,{}},now); home(); }
            else if (index==1) { timeoutIndex=(timeoutIndex+1)%6; settings(); index=1; }
            else if (index==2) { artworkView=!artworkView; settings(); index=2; }
            else if (index==4) { page=Page::Confirm; rows={{"Cancel",{}},{"Erase & restart",{}}}; index=0; }
        } else if (page==Page::Confirm) {
            if (index==1) push({Action::Erase,{},0,{}},now);
            settings();
        } else if (page==Page::Details) {
            if (!player.trackID.empty()) page=Page::Link;
            else menu();
        } else if (page==Page::Link) page=Page::Details;
        else if (rows[index].key==":retry") load(now);
        else if (page==Page::Queue) {
            if (rows[index].key==":current" || rows[index].key==":empty") load(now);
            else start(startBody({rows[index]},0,false),now);
        }
        else if (rows[index].key==":next") { cursors.push_back(next); load(now); }
        else if (rows[index].key==":prev") { cursors.pop_back(); load(now); }
        else if (page==Page::Recent) browse(index?Page::History:Page::Collections,now);
        else if (page==Page::Devices) {
            pending=-1;
            if (!chosenBody.empty() || !player.active) {
                target=rows[index].key; targetName=rows[index].label;
                if (!chosenBody.empty()) start(chosenBody,now);
                else {
                    page=Page::Choice; index=0;
                    rows={{"Resume",{}},{"Choose music",{}}};
                }
            } else if (push({Action::Transfer,rows[index].key,0,{}},now)) home();
        } else if (page==Page::History || page==Page::Collections) {
            selection=rows[index]; saved=std::move(rows); savedIndex=index; source=page; options();
        } else if (page==Page::Options) {
            auto key=rows[index].key;
            if (key==":info") {
                page=Page::Info; index=0;
                rows={{selection.artist,selection.key},{selection.album,{}},{selection.played,{}}};
                rows[0].image=selection.image;
            } else if (key==":one") start(startBody({selection},0,false),now);
            else start(contextBody(selection.context,key==":from"?selection.track:""),now);
        } else if (page==Page::Info) options();
        else start(startBody(rows,index,page==Page::Playlists),now);
    }
};
}
