#include "agents.hpp"
#include "demo.hpp"
#include "../firmware/system/shell.hpp"
#include <cassert>
using namespace dial;

App open(int entry) {
    App app;
    app.player=demo();
    app.knob(true,0);
    app.turn(entry,1);
    app.knob(false,2);
    return app;
}

int main() {
    {
        Shell s;
        s.switcher();
        s.input(3,false,false,1);
        s.select(false,false,2);
        assert(s.screen==Screen::Systems);
        s.input(1,false,false,3);
        s.select(false,false,4);
        assert(s.machine==1 && s.detail);
        s.select(true,false,5);
        assert(!s.detail && s.screen==Screen::Systems);
        s.select(true,false,6);
        assert(s.screen==Screen::Switcher && s.index==3 && s.spotify.jobs.empty());
    }
    {
        Shell s;
        auto& m=s.monitor;
        s.network=Link::Online;
        m.update(exampleAgents(1));
        assert(s.visible() && m.summary()==agents::State::Attention);
        s.switcher();
        s.input(2,false,false,1);
        s.select(false,false,2);
        assert(s.screen==Screen::Agents);
        s.select(false,false,3);
        s.input(1,false,false,4);
        s.select(false,false,5);
        assert(m.view==agents::View::Detail && m.index==1);
        m.update(exampleAgents(2));
        assert(m.index==0 && m.view==agents::View::Detail && m.summary()==agents::State::Working);
        m.update(exampleAgents(3));
        assert(m.view==agents::View::List && m.summary()==agents::State::Finished);
        m.data.expires=7;
        assert(m.status(true,7)==agents::Feed::Stale && m.status(false,6)==agents::Feed::Unreachable);
        s.select(false,false,7);
        assert(m.view==agents::View::List);
        // A brief failure keeps the rows until they expire. Recovery clears it.
        using agents::Feed;
        m.update({Feed::Unreachable,{},0});
        assert(m.status(true,6)==Feed::Online && !m.data.rows.empty() && m.view==agents::View::List);
        assert(m.status(true,7)==Feed::Unreachable && m.status(false,6)==Feed::Unreachable);
        m.open(6);
        assert(m.status(true,6)==Feed::Online && m.status(true,7)==Feed::Stale);
        // Real refusals and a removed pairing are never hidden.
        for (auto feed:{Feed::Denied,Feed::Invalid,Feed::Unpaired,Feed::Connecting}) {
            auto other=m;
            other.update({feed,{},0});
            assert(other.status(true,6)==feed && other.data.rows.empty() && other.view==agents::View::Face);
        }
        // Without earlier data the failure shows at once, and reopening starts clean.
        agents::Monitor first;
        first.update({Feed::Unreachable,{},0});
        assert(first.status(true,6)==Feed::Unreachable);
        first.open(6); assert(first.status(true,6)==Feed::Connecting);
        auto late=m;
        late.open(7); assert(late.status(true,7)==Feed::Connecting && late.view==agents::View::Face);
        first.update({Feed::Denied,{},0});
        first.open(6); assert(first.status(true,6)==Feed::Denied);
        s.select(true,false,8);
        assert(s.screen==Screen::Switcher && s.index==2 && s.spotify.jobs.empty());
        m.update(exampleAgents(0));
        assert(m.view==agents::View::Face && m.summary()==agents::State::Idle);
    }

    {
        agents::Schedule poll;
        for (unsigned wait:{4000,8000,16000,32000,32000}) {
            poll.finish(false,false,100);
            assert(poll.next==100+wait);
        }
        poll.finish(true,false,100); assert(poll.next==2100 && !poll.failures);
        poll.finish(true,true,100); assert(poll.next==10100);
    }
    {
        assert(signalLevel(0)==0 && signalLevel(-60)==4 && signalLevel(-61)==3 && signalLevel(-67)==3);
        assert(signalLevel(-68)==2 && signalLevel(-75)==2 && signalLevel(-76)==1);
        assert(string(signalLabel(-82))=="Weak" && string(signalLabel(0))=="No reading");
        assert(smoothSignal(0,-70)==-70);
        int dbm=-60;
        dbm=smoothSignal(dbm,-80); assert(dbm==-65);
        for (int i=0;i<30;++i) dbm=smoothSignal(dbm,-80);
        assert(dbm<=-79);
        for (int i=0;i<30;++i) dbm=smoothSignal(dbm,-50);
        assert(dbm>=-52);
    }

    for (int i=0;i<7;++i) {
        auto app=open(i);
        assert(app.page==Page(int(Page::Devices)+i));
        if (i<3 || i==6) {
            assert(app.loading && app.jobs.front().action==Action::Browse);
            simulate(app,3);
            assert(!app.loading && !app.rows.empty());
        }
        app.button(false,4);
        assert(app.page==Page::Menu && app.index==i);
        app.knob(true,5);
        assert(app.page==Page::Player);
    }
    assert(nextPlaybackPoll(1000,1500)==5000);
    assert(nextPlaybackPoll(1000,7000)==11000);
    using timing::retryRead;
    assert(retryRead(true,timing::transportError,50,15000,false));
    assert(retryRead(true,timing::readTimeout,6245,15000,false));
    assert(retryRead(true,0,9500,15000,false));
    assert(!retryRead(true,timing::readTimeout,9501,15000,false));
    assert(!retryRead(true,timing::readTimeout,16000,15000,false));
    assert(!retryRead(true,timing::transportError,50,15000,true));
    assert(!retryRead(false,timing::readTimeout,50,15000,false));
    for (int status : {200,401,403,429,503,-2,-3})
        assert(!retryRead(true,status,50,15000,false));
    CoverCooldown cooldown{"A",30000};
    assert(!cooldown.allows("A",29999) && cooldown.allows("A",30000));
    assert(cooldown.allows("B",1));
    App full;
    full.player=demo();
    for (int i=0;i<6;++i) full.button(false,i);
    full.knob(true,10); full.knob(false,11);
    assert(!full.loading && full.rows.front().key==":retry" && full.jobs.size()==6);
    full.jobs.pop_front(); full.knob(false,12);
    assert(full.loading && full.jobs.back().deadline==15012);
    auto late=open(0);
    auto idLate=late.jobs.front().serial;
    late.jobs.clear();
    late.result({idLate,{{"Late","late"}},{},{}},30002);
    assert(!late.loading && late.rows.front().key==":retry" && late.expired==1);
    auto queue=open(6);
    simulate(queue,3);
    assert(queue.page==Page::Queue && queue.rows.front().key==":current");
    queue.turn(2,4); queue.knob(false,5);
    assert(queue.page==Page::Player && queue.jobs.size()==1);
    assert(queue.jobs.front().action==Action::Play && queue.jobs.front().id=="home");
    assert(queue.jobs.front().content==R"({"uris":["spotify:track:two"]})");
    auto idleQueue=open(6);
    simulate(idleQueue,3); idleQueue.player={};
    idleQueue.turn(1,4); idleQueue.knob(false,5);
    assert(idleQueue.page==Page::Devices && idleQueue.jobs.front().action==Action::Browse);
    simulate(idleQueue,6); idleQueue.turn(1,7); idleQueue.knob(false,8);
    assert(idleQueue.page==Page::Player && idleQueue.jobs.front().id=="tv");
    assert(idleQueue.jobs.front().content==R"({"uris":["spotify:track:one"]})");
    queue=open(6); simulate(queue,3); queue.knob(false,5);
    assert(queue.jobs.size()==1 && queue.jobs.front().action==Action::Browse);
    auto fetch=queue.jobs.front(); queue.jobs.clear();
    queue.result({fetch.serial,{{"Current",":current"}},{},{}},6);
    assert(queue.rows.size()==2 && queue.rows.back().key==":empty");
    queue.knob(false,7); queue.player={}; simulate(queue,8);
    assert(queue.rows.size()==1 && queue.rows.front().key==":empty");
    queue.knob(false,9);
    assert(queue.jobs.front().page==Page::Queue && queue.jobs.front().action==Action::Browse);
    auto app=open(2);
    auto serial=app.jobs.front().serial;
    app.jobs.clear();
    app.result({serial,{{"One","spotify:track:one"},{"Two","spotify:track:two"}},"20",{}},3);
    app.turn(2,4); app.knob(false,5);
    assert(app.jobs.front().content=="20" && app.loading);
    auto id=app.jobs.front().serial;
    app.jobs.clear();
    app.result({serial,{{"Old","spotify:track:old"}},{},{}},6);
    assert(app.loading);
    app.result({id,{{"New","spotify:track:new"},{"Locked","spotify:track:locked",false}},{},{}},7);
    assert(app.rows.back().key==":prev");
    app.knob(false,8);
    assert(app.jobs.front().content==R"({"uris":["spotify:track:new"]})");
    assert(app.jobs.front().id=="home");
    auto recent=open(3);
    assert(recent.jobs.empty() && recent.rows.size()==2);
    recent.turn(1,4); recent.knob(false,5); simulate(recent,6);
    recent.knob(false,7); assert(recent.page==Page::Options);
    recent.turn(2,8); recent.knob(false,9);
    assert(recent.page==Page::Info && recent.rows[1].label=="Harbour Signals");
    recent.button(false,10); recent.button(false,11);
    recent.turn(1,12); recent.knob(false,13);
    assert(recent.rows.size()==2);
    recent.knob(false,14);
    assert(recent.page==Page::Player);
    assert(recent.jobs.front().content==R"({"uris":["spotify:track:lowtide"]})");
    auto albums=open(3);
    albums.knob(false,4); simulate(albums,5);
    albums.turn(1,6); albums.knob(false,7);
    albums.turn(1,8); albums.knob(false,9);
    assert(albums.page==Page::Player);
    assert(albums.jobs.front().content==R"({"context_uri":"spotify:album:harbour","offset":{"uri":"spotify:track:ferry"},"position_ms":0})");
    assert(contextBody("spotify:artist:invalid").empty());
    assert(contextBody("spotify:album:one","spotify:track:x\"").empty());
    auto playlists=open(1);
    simulate(playlists,3); playlists.knob(false,4);
    assert(playlists.page==Page::Player);
    assert(playlists.jobs.front().content==R"({"context_uri":"spotify:playlist:quiet"})");
    auto devices=open(0);
    simulate(devices,3); devices.turn(1,4); devices.knob(false,5);
    assert(devices.jobs.front().action==Action::Transfer && devices.jobs.front().id=="tv");
    auto settings=open(5);
    settings.turn(3,3); settings.knob(false,4); settings.knob(false,5);
    assert(settings.page==Page::Settings && settings.jobs.empty());
    settings.turn(3,6); settings.knob(false,7); settings.turn(1,8); settings.knob(false,9);
    assert(settings.jobs.front().action==Action::Erase);
    App control;
    control.player=demo();
    control.turn(1,0); control.turn(2,100); control.knob(true,120);
    assert(control.jobs.front().value==18 && control.jobs.front().id=="home");
    control.jobs.clear(); control.knob(true,130);
    control.turn(1,150);
    auto changed=demo(); changed.id="tv"; control.update(changed); control.tick(500);
    assert(control.jobs.empty());
    control.button(false,610);
    assert(control.jobs.size()==1 && control.jobs[0].action==Action::Next && control.jobs[0].deadline==5610);
    control.button(true,1300); assert(control.jobs.back().action==Action::Previous);
    assert(!spotifyID("a&device_id=tv"));
    assert(startBody({{"bad","spotify:track:ab\"cd"}},0,false).empty());
    App queued;
    queued.player=demo();
    queued.knob(false,1000);
    assert(!queued.player.playing && queued.player.position(2000)==83000);
    auto stale=demo();
    queued.update(stale);
    assert(!queued.player.playing);
    queued.knob(false,2200);
    stale.completed=queued.jobs.front().serial;
    stale.playing=false;
    queued.update(stale);
    assert(queued.player.playing && queued.player.position(3200)==84000);
    stale.completed=queued.jobs.back().serial;
    queued.update(stale);
    assert(!queued.player.playing);
    queued.jobs.clear();
    queued.turn(2,3300); queued.tick(3410);
    queued.turn(1,3450); queued.tick(3560);
    assert(queued.jobs.size()==1 && queued.volume()==18);
    queued.update(stale);
    assert(queued.volume()==18 && queued.adjusting(3600));
    queued.tick(9000);
    queued.update(stale);
    assert(queued.jobs.empty() && queued.volume()==12);
    auto retry=open(1);
    auto failed=retry.jobs.front().serial;
    retry.jobs.clear();
    retry.result({failed,{},{},"Spotify unreachable"},10);
    retry.knob(false,11);
    assert(retry.loading && retry.jobs.front().serial!=failed);
    retry.result({failed,{{"Stale","spotify:track:old"}},{},{}},12);
    assert(retry.loading);
    auto details=open(4);
    details.player.trackID="ferry";
    details.knob(false,10);
    assert(details.page==Page::Link);
    details.update(Player{});
    assert(details.page==Page::Details);
    App idle;
    idle.knob(false,3);
    assert(idle.page==Page::Devices && idle.jobs.front().action==Action::Browse);

    assert(idle.jobs.front().deadline==15003 && idle.player.name.empty());
    idle.tick(6000); assert(idle.loading);
    idle.tick(15004); assert(!idle.loading && idle.rows.front().key==":retry");
    idle.knob(false,15005);
    auto request=idle.jobs.front(); idle.jobs.clear();
    idle.result({request.serial,{},{},{}},15006);
    assert(!idle.rows.front().enabled && idle.rows.back().key==":retry");
    idle.update(demo()); assert(idle.page==Page::Player);
    App resume;
    resume.knob(false,1); simulate(resume,2);
    resume.turn(1,3); resume.knob(false,4);
    assert(resume.page==Page::Choice && resume.jobs.empty());
    resume.knob(false,5);
    auto job=resume.jobs.front(); resume.jobs.clear();
    assert(job.id=="tv" && job.action==Action::Resume && job.content.empty());
    Player noSession;
    noSession.completed=noSession.failedResume=job.serial;
    resume.update(noSession); assert(resume.page==Page::Music);
    resume.knob(false,6); simulate(resume,7); resume.knob(false,8);
    assert(resume.jobs.front().id=="tv" && resume.jobs.front().action==Action::Start);
    auto pick=open(1); pick.update(Player{}); simulate(pick,4);
    pick.knob(false,5); assert(pick.page==Page::Devices);
    simulate(pick,6); pick.turn(1,7); pick.knob(false,8);
    assert(pick.jobs.front().id=="tv" && pick.jobs.front().content==R"({"context_uri":"spotify:playlist:quiet"})");
    auto view=open(5);
    view.turn(1,1); view.knob(false,2);
    assert(view.artworkView && view.jobs.empty());
    view.knob(false,3); assert(!view.artworkView);
    ResumeChecks check;
    check.begin(500);
    assert(!check.interrupted(501,false));
    assert(check.interrupted(501,true)); // disconnect, quota, auth or standby
    assert(check.interrupted(500+timing::resumeLimit,false));
    check.begin(30000);
    assert(!check.interrupted(30001,false));
    assert(check.observe(false,false,false)==ResumeChecks::Wait);
    assert(check.observe(true,false,false)==ResumeChecks::Wait);
    assert(check.observe(true,false,false)==ResumeChecks::Wait);
    assert(check.observe(true,false,true)==ResumeChecks::Playing);
    check={};
    for (int i=0;i<2;++i) assert(check.observe(false,false,false)==ResumeChecks::Wait);
    assert(check.observe(false,false,false)==ResumeChecks::Unknown);
    check={};
    for (int i=0;i<2;++i) assert(check.observe(true,false,false)==ResumeChecks::Wait);
    assert(check.observe(true,false,false)==ResumeChecks::Inactive);
    check={};
    assert(check.observe(true,true,true)==ResumeChecks::Changed);
    for (int duration:{599,600,1499,1500}) {
        Shell s;
        s.spotify.player=demo();
        s.input(0,true,false,1);
        s.input(0,false,false,1+duration);
        assert((s.screen==Screen::Switcher)==(duration>=1500));
        assert((s.spotify.page==Page::Menu)==(duration>=600 && duration<1500));
        assert(s.spotify.jobs.empty()==(duration>=600));
    }
    Shell s;
    s.restore(255); assert(s.timeoutSeconds()==60);
    s.input(0,false,false,60000,true); assert(!s.asleep);
    s.input(0,false,false,120000); assert(s.asleep);
    s.input(0,true,false,120010); assert(s.visible());
    s.input(0,true,false,122000); s.input(0,false,false,122001);
    assert(s.visible() && s.spotify.jobs.empty());
    s.asleep=true;
    s.input(0,false,true,122002); s.input(0,false,false,122003);
    assert(s.visible() && s.spotify.jobs.empty());
    s.asleep=true; s.input(1,false,false,122004);
    assert(s.visible() && s.spotify.jobs.empty());
    s.spotify=open(1);
    s.input(0,true,false,122010); assert(s.cue(122610));
    s.input(0,true,false,123510); s.input(0,false,false,123511);
    assert(s.screen==Screen::Switcher);
    s.input(1,true,false,123520); s.input(0,false,false,123521);
    assert(s.screen==Screen::Settings);
    simulate(s.spotify,123522);
    assert(!s.spotify.loading && !s.spotify.rows.empty());
    s.saveTimeout=[](uint8_t){return false;};
    s.select(false,false,123523); assert(s.saveFailed && s.timeoutSeconds()==60);
    static uint8_t persisted;
    s.saveTimeout=[](uint8_t n){persisted=n; return true;};
    s.select(false,false,123524);
    Shell reboot; reboot.restore(persisted); assert(reboot.timeoutSeconds()==120);
    s.refresh=false; s.switcher(); s.input(-1,true,false,123530); s.input(0,false,false,123531);
    assert(s.visible() && s.refresh && s.spotify.page==Page::Playlists);
    s.spotify=App{}; s.spotify.player=demo();
    s.input(0,false,true,123540); s.input(0,false,false,125540);
    assert(s.spotify.jobs.back().action==Action::Previous);

    // Navigating to the first album while its neighbour is still loading
    // must not strand that neighbour in the disabled state on Back.
    auto async=open(3);
    async.knob(false,4); simulate(async,5);
    async.rows[1].enabled=false;
    auto reply=async.rows[1]; reply.label="Resolved"; reply.enabled=true;
    async.knob(false,6); async.metadata(reply); async.button(false,7);
    assert(async.rows[1].label=="Resolved" && async.rows[1].enabled);
    auto delayed=open(2);
    auto token=delayed.jobs.front().serial;
    delayed.jobs.clear(); delayed.tick(30003);
    delayed.result({token,{{"Late","spotify:track:late"}},{},{}},30004);
    assert(!delayed.loading && delayed.rows[0].key==":retry");
    App other;
    other.knob(false,0); simulate(other,1); other.knob(false,2);
    other.knob(false,3);
    auto external=demo(); external.id="another"; external.volume=-1;
    external.completed=other.jobs.front().serial; other.jobs.clear();
    other.update(external); assert(other.page==Page::Player && other.volume()==-1);
    other.turn(1,4); other.tick(400); assert(other.jobs.empty());
    external.volume=25; other.update(external); assert(other.volume()==25);
    other.knob(false,410); assert(other.jobs.front().id=="another");
    App context;
    context.knob(false,0); simulate(context,1); context.knob(false,2);
    context.turn(1,3); context.knob(false,4);
    context.turn(2,5); context.knob(false,6);
    context.turn(1,7); context.knob(false,8); simulate(context,9);
    context.knob(false,10); context.turn(1,11); context.knob(false,12);
    assert(context.jobs.front().action==Action::Start && context.jobs.front().id=="home");
    assert(context.jobs.front().content==R"({"context_uri":"spotify:playlist:quiet","offset":{"uri":"spotify:track:ferry"},"position_ms":0})");
}
