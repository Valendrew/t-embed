#pragma once
#include "../apps/spotify/app.hpp"
#include "link.hpp"
#include "../apps/agents/app.hpp"

#include "../apps/systems/app.hpp"
namespace dial {
enum class Screen { Spotify, Switcher, Settings, Wifi, Agents, Systems };

struct Shell {
    App spotify;
    agents::Monitor monitor;
    systems::Data machines;
    int machine=0;
    bool detail=false;
    Screen screen=Screen::Spotify, previous=Screen::Spotify;
    Link network=Link::Unconfigured;
    int index=0, setting=0, battery=-1;
    int signal=0, channel=0;
    string clock;
    bool asleep=false, refresh=false, saveFailed=false;
    uint64_t lastInput=0;
    bool (*saveTimeout)(uint8_t)=nullptr;
    static constexpr int durations[]={15,30,60,120,300,0};
    uint8_t timeout=2;
    void restore(uint8_t value) { timeout=value<6?value:2; }
    int timeoutSeconds() const { return durations[timeout]; }
    string timeoutLabel() const {
        int n=timeoutSeconds();
        return !n?"Off":n<60?std::to_string(n)+" sec":std::to_string(n/60)+" min";
    }
    bool visible() const { return !asleep && screen==Screen::Spotify; }
    void show(Screen next) {
        if (next==Screen::Spotify && !visible()) refresh=true;
        screen=next;
    }
    void switcher() {
        if (screen==Screen::Switcher) { show(previous); return; }
        previous=screen;
        index=visible()?0:screen==Screen::Systems?3:screen==Screen::Agents?2:1;
        show(Screen::Switcher);
    }
    void select(bool button,bool held,uint64_t now) {
        if (visible()) {
            if (button) spotify.button(held,now);
            else spotify.knob(held,now);
        } else if (screen==Screen::Switcher) {
            show(button?previous:index==3?Screen::Systems:index==2?Screen::Agents:index?Screen::Settings:Screen::Spotify);
        } else if (screen==Screen::Systems) {
            if (button && !detail) switcher();
            else detail=!detail;
        } else if (screen==Screen::Agents) {
            if (monitor.status(network==Link::Online,now)!=agents::Feed::Online) {
                if (button) switcher();
                return;
            }
            if (button && monitor.view==agents::View::Face) switcher();
            else monitor.select(button);
        } else if (screen==Screen::Wifi) show(Screen::Settings);
        else if (button) switcher();
        else if (setting==0) {
            auto next=(timeout+1)%6;
            saveFailed=saveTimeout && !saveTimeout(next);
            if (!saveFailed) timeout=next;
        } else show(Screen::Wifi);
    }
    struct Key { bool down=false, consumed=false; uint64_t start=0; };
    Key dial, side;
    bool cue(uint64_t now) const { return dial.down && !dial.consumed && now-dial.start>=timing::hold; }
    void input(int turn,bool knob,bool button,uint64_t now,bool usb=false) {
        bool gesture=turn || knob || button || dial.down || side.down;
        if (gesture || usb) {
            lastInput=now;
            if (asleep) {
                asleep=false;
                refresh=visible();
                dial.consumed=knob;
                side.consumed=button;
                turn=0;
            }
        } else if (timeoutSeconds() && now-lastInput>=1000ULL*timeoutSeconds()) asleep=true;
        if (turn) {
            if (visible()) spotify.turn(turn,now);
            else if (screen==Screen::Switcher) index=std::clamp(index+turn,0,3);
            else if (screen==Screen::Systems) machine=std::clamp(machine+turn,0,1);
            else if (screen==Screen::Agents && monitor.status(network==Link::Online,now)==agents::Feed::Online) monitor.turn(turn);
            else if (screen==Screen::Settings) setting=std::clamp(setting+turn,0,1);
        }
        auto key=[&](Key& k,bool pressed,bool other) {
            if (pressed && !k.down) k.start=now;
            if ((k.down || pressed) && !k.consumed) {
                if (!other && now-k.start>=1500) { switcher(); k.consumed=true; }
                else if (!pressed) select(other,now-k.start>=timing::hold,now);
            }
            k.down=pressed;
            if (!pressed) k.consumed=false;
        };
        key(dial,knob,false);
        key(side,button,true);
    }
};
}
