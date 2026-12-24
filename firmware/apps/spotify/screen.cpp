#include "screen.hpp"
#include <lvgl.h>
#include <array>
#include <cstring>
#include <unordered_map>

LV_FONT_DECLARE(dial_13)
LV_FONT_DECLARE(dial_19)
LV_FONT_DECLARE(dial_27)

namespace {
using namespace dial;
constexpr int paper=0x121518, ink=0xf2f1e9, grey=0xb0babd, accent=0xff794b, line=0x374044;
constexpr const char* names[]={"SPOTIFY","SPOTIFY  /  MENU","PLAYBACK DEVICE","PLAYLISTS",
    "LIKED SONGS","RECENTLY PLAYED","TRACK DETAILS","SPOTIFY SETTINGS","QUEUE  /  PLAY TRACK","ERASE SETUP?","LINK","OUTPUT","CHOOSE MUSIC","PLAYLISTS & ALBUMS","TRACKS","OPTIONS","TRACK DETAILS"};
string number(int n) { return (n<10?"0":"")+std::to_string(n); }

lv_obj_t* box(int x,int y,int w,int h,int color,int radius=0) {
    auto o=lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);
    lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
    lv_obj_set_style_radius(o,radius,0);
    return o;
}
lv_obj_t* label(int x,int y,int width,const lv_font_t* font,int color=ink,
                lv_text_align_t align=LV_TEXT_ALIGN_LEFT,bool moving=false) {
    auto o=lv_label_create(lv_screen_active());
    lv_obj_set_pos(o,x,y);
    lv_obj_set_size(o,width,font->line_height);
    lv_label_set_long_mode(o,moving?LV_LABEL_LONG_SCROLL_CIRCULAR:LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(o,font,0);
    lv_obj_set_style_base_dir(o,LV_BASE_DIR_AUTO,0);
    lv_obj_set_style_text_align(o,align==LV_TEXT_ALIGN_LEFT?LV_TEXT_ALIGN_AUTO:align,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    return o;
}
// LVGL stores Arabic text in contextual forms. Comparing to that string
// would reset the scrolling animation on each redraw.
std::unordered_map<lv_obj_t*,string> logicalText;
void put(lv_obj_t* o,const string& value) {
    auto it=logicalText.find(o);
    if (it!=logicalText.end() && it->second==value) return;
    // LVGL's default speed has a 10 s ceiling, so long titles race past.
    // Use a literal duration for the full loop, including the wrap gap.
    // Set it for list rows too, before they switch from dots to scrolling.
    const auto* font=lv_obj_get_style_text_font(o,0);
    int width=lv_text_get_width(value.c_str(),value.size(),font,0);
    int gap=lv_font_get_glyph_width(font,' ',' ')*LV_LABEL_WAIT_CHAR_COUNT;
    lv_obj_set_style_anim_duration(o,(width+gap)*33,0);
    logicalText[o]=value;
    lv_label_set_text(o,value.c_str());
}
// One screen exists at a time, so every top bar shares these objects.
lv_obj_t *bars[4], *cross[2];
lv_obj_t* statusBar() {
    static const lv_point_precise_t strokes[2][2]={{{0,0},{6,6}},{{0,6},{6,0}}};
    for (int i=0;i<4;i++) bars[i]=box(293+i*4,18-i*3,2,4+i*3,line);
    for (int i=0;i<2;i++) {
        cross[i]=lv_line_create(lv_screen_active());
        lv_line_set_points(cross[i],strokes[i],2);
        lv_obj_set_pos(cross[i],290,8);
        lv_obj_set_style_line_width(cross[i],2,0);
        lv_obj_set_style_line_color(cross[i],lv_color_hex(accent),0);
    }
    return label(190,10,96,&dial_13,ink,LV_TEXT_ALIGN_RIGHT);
}
void putStatus(lv_obj_t* info,const string& text,const Shell& shell) {
    put(info,text);
    bool online=shell.network==Link::Online;
    int level=online?signalLevel(shell.signal):0;
    for (int i=0;i<4;i++)
        lv_obj_set_style_bg_color(bars[i],lv_color_hex(i>=level?line:level==1?accent:ink),0);
    for (auto o:cross) lv_obj_set_flag(o,LV_OBJ_FLAG_HIDDEN,online || shell.network==Link::Connecting);
}
string signalText(const Shell& shell) {
    return string(signalLabel(shell.signal))+(shell.signal<0?"  "+std::to_string(shell.signal)+" dBm":"");
}
#include "../agents/view.inc"
#include "../systems/view.inc"
}
void draw(const dial::Shell& shell,uint64_t now) {
    using namespace dial;
    if (shell.asleep) return;
    auto& a=shell.spotify;
    auto status=shell.cue(now)?string("HOLD  Apps"):shell.clock+
        (shell.battery>=0?"   "+std::to_string(shell.battery)+"%":"");
    static Screen active=Screen::Spotify;
    bool changed=active!=shell.screen;
    active=shell.screen;
    auto& p=a.player;
    static Page last=Page::Confirm;
    static lv_obj_t *canvas,*qr,*symbol,*state;
    static std::shared_ptr<Cover> shown;
    static string link;
    static bool hasArt=false, wasLarge=false;
    bool art=a.page==Page::Player && a.cover && a.cover->url==p.image;
    bool large=art && a.artworkView;
    static lv_obj_t* artist;
    static lv_obj_t *head,*info,*device,*title,*bar,*vol,*foot,*hint,*highlight;
    static std::array<lv_obj_t*,3> nums,items;
    static lv_obj_t* arrow;
    static std::array<lv_obj_t*,3> thumbs, types;
    static std::array<std::shared_ptr<Cover>,3> icons;
    int start=std::max(0,std::min(a.index-1,int(a.rows.size())-3));
    bool list=a.page!=Page::Player && a.page!=Page::Details && a.page!=Page::Link;
    if (active==Screen::Systems) {
        if (changed) { icons={}; shown.reset(); }
        drawSystems(shell,status,now,changed);
        return;
    }
    if (active==Screen::Agents) {
        if (changed) { icons={}; shown.reset(); }
        drawAgents(shell,status,now,changed);
        return;
    }
    if (active!=Screen::Spotify) {
        bool apps=active==Screen::Switcher, help=active==Screen::Wifi;
        int offset=apps && shell.index==3?1:0;
        int focus=apps?shell.index-offset:shell.setting;
        if (changed) {
            logicalText.clear();
            lv_obj_clean(lv_screen_active());
            icons={}; shown.reset();
            head=label(13,10,188,&dial_13);
            info=statusBar();
            box(13,31,294,1,line);
            if (help) {
                items[0]=label(13,45,294,&dial_19);
                items[1]=label(13,80,294,&dial_13);
                items[2]=label(13,105,294,&dial_13,accent);
            } else {
                highlight=box(9,39,302,38,accent,4);
                for (int j=0;j<(apps?3:2);++j) {
                    nums[j]=label(18,51+j*42,29,&dial_13);
                    items[j]=label(51,46+j*42,230,&dial_19);
                }
                arrow=label(284,45,16,&dial_19,paper,LV_TEXT_ALIGN_RIGHT);
                put(arrow,"›");
            }
            if (!apps) foot=label(13,143,294,&dial_13,grey);
        }
        put(head,apps?"APPS  /  "+number(shell.index+1)+" OF 04":help?"SETTINGS  /  WI-FI":"SETTINGS");
        putStatus(info,status,shell);
        if (help) {
            bool setup=shell.network==Link::Unconfigured;
            bool online=shell.network==Link::Online;
            int level=signalLevel(shell.signal);
            put(items[0],setup?"Set up over USB":online?signalText(shell):
                shell.network==Link::Connecting?"Connecting":"Wi-Fi offline");
            put(items[1],setup?"Follow docs/setup.md on your PC":!online?"Check the router, or change network:":
                level==1?"Move closer to the router":level==2?"Usable, closer is better":"Range is fine here");
            put(items[2],setup?"Login required for first setup":"Change: tools/board.py wifi");
            put(foot,"BTN   Back"+(online && shell.channel?"   /   Channel "+std::to_string(shell.channel):string()));
        } else {
            lv_obj_set_y(highlight,39+focus*42);
            lv_obj_set_y(arrow,45+focus*42);
            const char* links[]={"No setup","Offline","Connecting","Online"};
            for (int j=0;j<(apps?3:2);++j) {
                auto color=lv_color_hex(j==focus?paper:ink);
                lv_obj_set_style_text_color(nums[j],color,0);
                lv_obj_set_style_text_color(items[j],color,0);
                put(nums[j],number(j+1+offset));
                put(items[j],apps?string(j+offset==3?"Systems":j+offset==2?"Agents":j+offset?"Settings":"Spotify"):
                    j?"Wi-Fi   "+(shell.network==Link::Online?signalText(shell):links[int(shell.network)]):"Timeout   "+shell.timeoutLabel());
            }
            if (!apps) put(foot,shell.saveFailed?"Timeout not saved":
                "Battery   "+(shell.battery<0?string("Unavailable"):std::to_string(shell.battery)+"%"));
        }
        return;
    }
    if (changed || !head || a.page!=last || art!=hasArt || large!=wasLarge) {
        logicalText.clear(); wasLarge=large;
        lv_obj_clean(lv_screen_active());
        icons={}; shown.reset(); link.clear(); hasArt=art;
        lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(paper),0);
        head=label(13,10,188,&dial_13);
        info=statusBar();
        box(13,31,294,1,line);
        if (a.page==Page::Link) {
            qr=lv_qrcode_create(lv_screen_active());
            lv_qrcode_set_size(qr,116);
            lv_obj_set_style_border_width(qr,10,0);
            lv_obj_set_style_border_color(qr,lv_color_white(),0);
            lv_obj_center(qr);
        } else if (list) {
            highlight=box(9,39+(a.index-start)*42,302,38,accent,4);
            for (int j=0;j<3;++j) {
                nums[j]=label(18,51+j*42,29,&dial_13);
                bool collections=a.page==Page::Collections;
                items[j]=label(51,(collections?38:46)+j*42,230,&dial_19,ink);
                types[j]=label(51,60+j*42,230,&dial_13,grey);
                thumbs[j]=lv_canvas_create(lv_screen_active());
                lv_obj_set_pos(thumbs[j],15,42+j*42);
                lv_obj_set_style_transform_pivot_x(thumbs[j],0,0);
                lv_obj_set_style_transform_pivot_y(thumbs[j],0,0);
                lv_obj_set_style_transform_scale(thumbs[j],128,0);
            }
            arrow=label(284,45+(a.index-start)*42,16,&dial_19,paper,LV_TEXT_ALIGN_RIGHT);
        } else {
            if (a.page==Page::Player) {
                box(83,4,106,24,accent,4);
                symbol=label(88,6,22,&lv_font_montserrat_18,paper,LV_TEXT_ALIGN_CENTER);
                state=label(112,9,72,&dial_13,paper,LV_TEXT_ALIGN_CENTER);
            }
            int x=large?149:art?89:13;
            if (art) {
                canvas=lv_canvas_create(lv_screen_active());
                lv_obj_set_pos(canvas,large?10:13,large?36:39);
                lv_obj_set_style_transform_pivot_x(canvas,0,0);
                lv_obj_set_style_transform_pivot_y(canvas,0,0);
            }
            if (large) {
                device=label(x,39,158,&dial_13,grey,LV_TEXT_ALIGN_LEFT,true);
                title=label(x,59,158,&dial_19,ink,LV_TEXT_ALIGN_LEFT,true);
                artist=label(x,84,158,&dial_13,ink,LV_TEXT_ALIGN_LEFT,true);
                box(x,109,158,4,line,2);
                bar=box(x,109,1,4,accent,2);
                vol=label(x,120,76,&dial_13);
                hint=label(229,120,78,&dial_13,grey,LV_TEXT_ALIGN_RIGHT);
                foot=label(x,144,158,&dial_13,grey,LV_TEXT_ALIGN_LEFT,true);
            } else {
                device=label(x,43,307-x,&dial_13,grey,LV_TEXT_ALIGN_LEFT,true);
                title=label(x,62,307-x,&dial_27,ink,LV_TEXT_ALIGN_LEFT,true);
                box(13,114,225,5,line,2);
                bar=box(13,114,1,5,accent,2);
                vol=label(239,109,68,&dial_13,ink,LV_TEXT_ALIGN_RIGHT);
                box(13,133,294,1,line);
                foot=label(13,143,218,&dial_13,ink,LV_TEXT_ALIGN_LEFT,true);
                hint=label(232,143,75,&dial_13,grey,LV_TEXT_ALIGN_RIGHT);
            }
        }
        last=a.page;
    }
    if (a.page==Page::Link) {
        put(head,"SPOTIFY");
        putStatus(info,shell.cue(now)?status:"BACK",shell);
        if (link!=p.trackID) {
            link=p.trackID;
            auto url="https://open.spotify.com/track/"+link;
            lv_qrcode_update(qr,url.data(),url.size());
        }
        return;
    }
    if (art && shown!=a.cover) {
        shown=a.cover;
        lv_canvas_set_buffer(canvas,shown->pixels.data(),shown->side,shown->side,LV_COLOR_FORMAT_RGB565);
        lv_obj_set_style_transform_scale(canvas,256*(large?128:64)/shown->side,0);
        lv_obj_invalidate(canvas);
    }
    put(head,a.heading().empty()?names[int(a.page)]:a.heading());
    if (a.page==Page::Player) {
        auto badge=a.badge(now);
        put(symbol,badge=="NEXT"?LV_SYMBOL_NEXT:badge=="PREV"?LV_SYMBOL_PREV:
                   p.playing?LV_SYMBOL_PLAY:p.active?LV_SYMBOL_PAUSE:LV_SYMBOL_STOP);
        put(state,badge=="PLAY"?"PLAYING":badge=="PAUSE"?"PAUSED":badge);
    }
    putStatus(info,status,shell);
    if (list) {
        bool ready=!a.loading && !a.rows.empty() && a.rows[a.index].enabled;
        lv_obj_set_y(highlight,39+(a.index-start)*42);
        lv_obj_set_y(arrow,45+(a.index-start)*42);
        lv_obj_set_style_bg_color(highlight,lv_color_hex(ready?accent:line),0);
        put(arrow,ready?"›":"");
        for (int j=0;j<3;++j) {
            int k=start+j;
            bool exists=k<int(a.rows.size());
            bool selected=k==a.index;
            int color=selected && ready?paper:ink;
            lv_obj_set_style_text_color(nums[j],lv_color_hex(color),0);
            lv_obj_set_style_text_color(items[j],lv_color_hex(color),0);
            auto mode=selected?LV_LABEL_LONG_SCROLL_CIRCULAR:LV_LABEL_LONG_DOT;
            if (lv_label_get_long_mode(items[j])!=mode) lv_label_set_long_mode(items[j],mode);
            auto icon=exists?a.rows[k].art:nullptr;
            if (icon && icons[j]!=icon) {
                icons[j]=icon;
                lv_canvas_set_buffer(thumbs[j],icon->pixels.data(),64,64,LV_COLOR_FORMAT_RGB565);
                lv_obj_invalidate(thumbs[j]);
            }
            lv_obj_set_flag(thumbs[j],LV_OBJ_FLAG_HIDDEN,!icon);
            lv_obj_set_style_text_color(types[j],lv_color_hex(color),0);
            put(types[j],exists && a.page==Page::Collections && !a.rows[k].context.empty()?
                (musicURI(a.rows[k].context,true)?"Playlist":"Album"):"");
            string marker=exists && !icon?number(k+1):"";
            if (exists && a.page==Page::Queue) {
                auto& key=a.rows[k].key;
                marker=key==":current"?"NOW":musicURI(key,false)?
                    number(k+(a.rows.front().key==":current"?0:1)):"";
            }
            put(nums[j],marker);
            put(items[j],exists?a.rows[k].label:(j==0?(now-a.loadAt>=timing::slowList?"Still connecting...":"Loading…"):""));
        }
        return;
    }
    int progress=p.position(now);
    int level=p.duration?int(100LL*progress/p.duration):0;
    if (a.page==Page::Details) {
        const auto& row=a.rows[a.index];
        put(device,number(a.index+1)+"  /  "+row.label);
        put(title,a.index==3?minutes(progress)+" / "+minutes(p.duration):
            (row.key.empty()?"Unavailable":row.key));
        put(vol,minutes(progress));
        put(foot,"TURN   More details");
        put(hint,"BACK");
    } else {
        if (large) put(artist,p.artist);
        put(device,large?p.name:p.name+(p.artist.empty()?"":"   /   "+p.artist));
        put(title,p.title.empty()?(p.offline?"Connection error":"Idle"):p.title);
        if (a.adjusting(now) && a.volume()>=0) level=a.volume();
        put(vol,p.duration?"-"+minutes(p.duration-progress+999):"--:--");
        auto message=a.status(now);
        put(foot,message.empty()?(p.offline?"Click to retry":!p.active?"Choose playback device":a.adjusting(now)?"VOLUME":large?p.album:"BTN  Tap Next / Hold Prev"):message);
        put(hint,a.volume()<0?"VOL  --":"VOL "+std::to_string(a.volume())+"%");
    }
    int width=(large?158:225)*level/100;
    if (lv_obj_get_width(bar)!=width) lv_obj_set_width(bar,width);
}
