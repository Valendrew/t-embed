#include "demo.hpp"
#include "agents.hpp"
#include "screen.hpp"
#include "cover.hpp"
#include <fstream>
#include <SDL.h>
#include <lvgl.h>
#include <cstdio>

LV_FONT_DECLARE(dial_13)
LV_FONT_DECLARE(dial_19)
LV_FONT_DECLARE(dial_27)

static bool checkLabels(dial::Shell shell, uint64_t now) {
    auto& app=shell.spotify;
    for (auto font : {&dial_13,&dial_19,&dial_27}) {
        for (char32_t c : U"ཚེ◑कᯥམ❢꩜ᦄજ‡༦≼≽༅𑿗◈𑿠ಌ𓁹᯼") {
            if (!c) break;
            lv_font_glyph_dsc_t glyph{};
            if (!lv_font_get_glyph_dsc(font,&glyph,c,0) || glyph.is_placeholder || !glyph.box_w) {
                std::fprintf(stderr,"Missing U+%04X at height %d\n",unsigned(c),font->line_height);
                return false;
            }
        }
    }
    app.player.title="A long title with enough text to exceed the default ten second loop";
    draw(shell,now);
    lv_obj_update_layout(lv_screen_active());
    auto screen=lv_screen_active();
    for (uint32_t i=0;i<lv_obj_get_child_count(screen);++i) {
        auto obj=lv_obj_get_child(screen,i);
        if (!lv_obj_check_type(obj,&lv_label_class) || lv_label_get_text(obj)!=app.player.title) continue;
        auto anim=lv_anim_get(obj,nullptr);
        return anim && anim->duration>10000 && anim->duration==33*std::abs(anim->end_value-anim->start_value);
    }
    return false;
}

static uint16_t pixels[320*170];
static SDL_Surface* surface;
static SDL_Window* window;

static void flush(lv_display_t* display, const lv_area_t*, uint8_t*) {
    SDL_BlitScaled(surface, nullptr, SDL_GetWindowSurface(window), nullptr);
    SDL_UpdateWindowSurface(window);
    lv_display_flush_ready(display);
}

int main(int argc, char** argv) {
    bool smoke = argc > 1 && std::string(argv[1]) == "--smoke";
    if (SDL_Init(SDL_INIT_VIDEO)) return std::fprintf(stderr,"%s\n", SDL_GetError()), 1;
    window = SDL_CreateWindow("Remote | Arrows: turn    Enter: knob    Space: button",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 340, 0);
    surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels,320,170,16,640,SDL_PIXELFORMAT_RGB565);
    if (!window || !surface || !SDL_GetWindowSurface(window)) {
        std::fprintf(stderr,"%s\n",SDL_GetError());
        return 1;
    }
    lv_init();
    lv_tick_set_cb(SDL_GetTicks);
    auto display = lv_display_create(320,170);
    lv_display_set_buffers(display,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display,flush);
    dial::Shell shell;
    auto& remote=shell.spotify;
    shell.network=dial::Link::Online;
    shell.signal=-58; shell.channel=11;
    remote.player=dial::demo(); shell.battery=84; shell.clock="13:30";
    shell.monitor.update(exampleAgents(1));
    shell.machines.feed=dial::agents::Feed::Online;
    shell.machines.hosts[0]={12,24,61,53,73471,41772,5,4,75,1};
    shell.machines.hosts[1]={8,8,37,46,52307,269289,78,12,-1,-1,0,1};
    bool knobDown=false, buttonDown=false;
    bool running = true;
    while (running) {
        SDL_Event event;
        auto now = SDL_GetTicks64();
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = false;
            if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) continue;
            auto key = event.key.keysym.sym;
            bool down=event.type==SDL_KEYDOWN;
            if (key==SDLK_RETURN) knobDown=down;
            if (key==SDLK_SPACE) buttonDown=down;
            if (down && key>=SDLK_0 && key<=SDLK_6) {
                shell.show(dial::Screen::Agents);
                shell.monitor={}; shell.monitor.update(exampleAgents(key-SDLK_0));
            }
            if (down && key==SDLK_ESCAPE) running=false;
            if (down && key==SDLK_s) { shell.asleep=true; continue; }
            if (down && key==SDLK_i) remote.player=dial::Player{};
            int turn=down?(key==SDLK_RIGHT)-(key==SDLK_LEFT):0;
            shell.input(turn,knobDown,buttonDown,now);
        }
        shell.input(0,knobDown,buttonDown,now);
        remote.tick(now);
        dial::simulate(remote,now);
        static bool blank=false;
        if (shell.asleep) {
            if (!blank) {
                SDL_FillRect(SDL_GetWindowSurface(window),nullptr,0);
                SDL_UpdateWindowSurface(window);
            }
        } else {
            if (blank) lv_obj_invalidate(lv_screen_active());
            draw(shell,now);
            lv_timer_handler();
        }
        blank=shell.asleep;
        if (smoke) {
            lv_refr_now(display);
            if (!checkLabels(shell,now)) return 4;
            if (argc<=2) {
                shell.show(dial::Screen::Agents);
                for (int i=0;i<3;++i) {
                    draw(shell,now);
                    lv_refr_now(display);
                    shell.monitor.select(false);
                }
            } else {
                auto save=[&](const char* name) {
                    draw(shell,now);
                    lv_refr_now(display);
                    SDL_SaveBMP(surface,(std::string(argv[2])+"/"+name+".bmp").c_str());
                };
                save("player");
                shell.switcher(); save("apps");
                shell.index=3; save("apps-end");
                shell.show(dial::Screen::Systems); save("systems");
                shell.detail=true; save("pc");
                shell.machine=1; save("pi");
                shell.detail=false; shell.machines.hosts[1].age=91; save("stale");
                shell.show(dial::Screen::Agents); save("agents");
                shell.monitor.select(false); save("sessions");
                shell.monitor.turn(3); save("sessions-end");
                shell.monitor.select(false); save("session");
                shell.monitor.view=dial::agents::View::Face;
                for (int i=0;i<=6;++i) {
                    shell.monitor={}; shell.monitor.update(exampleAgents(i));
                    if (i==5) {
                        shell.show(dial::Screen::Systems);
                        auto data=shell.machines; shell.machines={dial::agents::Feed::Unreachable};
                        save("systems-relay"); shell.machines=data;
                        shell.show(dial::Screen::Agents);
                    }
                    save(("agent-"+std::to_string(i)).c_str());
                }
                shell.show(dial::Screen::Settings); save("settings");
                shell.show(dial::Screen::Wifi); save("wifi-strong");
                shell.signal=-64; save("wifi-good");
                shell.signal=-71; save("wifi-fair");
                shell.signal=-82; save("wifi-weak");
                shell.signal=-58; shell.show(dial::Screen::Settings);
                shell.battery=100; save("battery-full"); shell.battery=84;
                shell.setting=1; save("settings-wifi"); shell.network=dial::Link::Offline; save("offline");
                shell.show(dial::Screen::Agents); save("agents-no-wifi");
                shell.show(dial::Screen::Settings);
                shell.network=dial::Link::Connecting; save("connecting");
                shell.show(dial::Screen::Wifi); save("wifi");
                shell.network=dial::Link::Unconfigured; save("setup");
                shell.show(dial::Screen::Spotify);
                auto demo=remote.player;
                remote.player={}; save("idle");
                remote.player=demo;
                auto originalTitle=remote.player.title;
                remote.player.title="ཚེ ◑ क ᯥ མ ❢ ꩜ ᦄ જ ‡";
                save("glyphs");
                remote.player.title="༦ ≼≽ ༅ 𑿗 ◈ 𑿠 ಌ 𓁹 ᯼";
                save("symbols");
                remote.player.title=originalTitle;
                remote.player.playing=false; save("paused");
                remote.player.playing=true;
                if (argc>3) {
                    std::ifstream file(argv[3],std::ios::binary);
                    std::string jpeg((std::istreambuf_iterator<char>(file)),{});
                    remote.cover=std::make_shared<dial::Cover>();
                    if (!dial::decodeCover(jpeg,*remote.cover)) return 2;
                    save("cover");
                    auto classic=remote;
                    remote.artworkView=true;
                    remote.cover=std::make_shared<dial::Cover>();
                    remote.cover->side=128;
                    if (!dial::decodeCover(jpeg,*remote.cover)) return 3;
                    save("artwork");
                    remote.player.title="سلام يا عالم";
                    remote.player.artist="שלום עולם";
                    save("rtl");
                    remote=classic;
                }
                auto recent=remote;
                remote.knob(true,now); remote.turn(6,now); remote.knob(false,now);
                dial::simulate(remote,now); save("queue");
                remote.rows[0].label="A long queue title that extends beyond the available row"; save("long");
                remote=recent; remote.player={}; remote.player.offline=true; remote.player.issue="Waiting for Wi-Fi"; save("disconnected");
                remote=recent;
                remote.knob(true,now); remote.turn(3,now); remote.knob(false,now); save("recent");
                remote.knob(false,now); dial::simulate(remote,now); save("collections");
                remote.knob(false,now); save("options");
                remote=recent;
                remote.turn(1,now); save("volume");
                remote.knob(true,now); save("menu");
                remote.turn(1,now); remote.knob(false,now); dial::simulate(remote,now); save("playlists");
                remote.button(false,now); remote.turn(3,now); remote.knob(false,now); save("details");
                remote.player.trackID="0123456789012345678901";
                remote.knob(false,now); save("link");
            }
            return std::count_if(std::begin(pixels), std::end(pixels),
                [](auto pixel){ return pixel != pixels[0]; }) > 100 ? 0 : 1;
        }
        SDL_Delay(16);
    }
    SDL_FreeSurface(surface);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
