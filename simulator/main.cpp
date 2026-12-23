#include "demo.hpp"
#include "screen.hpp"
#include "cover.hpp"
#include <fstream>
#include <SDL.h>
#include <lvgl.h>
#include <cstdio>

LV_FONT_DECLARE(dial_13)
LV_FONT_DECLARE(dial_19)
LV_FONT_DECLARE(dial_27)

static bool checkLabels(dial::App app, uint64_t now) {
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
    draw(app,now);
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
    dial::App remote;
    remote.player=dial::demo(); remote.battery=84; remote.clock="13:30";
    uint64_t knobDown = 0, buttonDown = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        auto now = SDL_GetTicks64();
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = false;
            if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) continue;
            auto key = event.key.keysym.sym;
            if (event.type == SDL_KEYUP) {
                if (key == SDLK_RETURN) remote.knob(now-knobDown >= dial::timing::hold, now);
                if (key == SDLK_SPACE) remote.button(now-buttonDown >= dial::timing::hold, now);
            } else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
                remote.turn(key == SDLK_RIGHT ? 1 : -1, now);
            } else if (!event.key.repeat) {
                if (key == SDLK_ESCAPE) running = false;
                if (key == SDLK_RETURN) knobDown = now;
                if (key == SDLK_SPACE) buttonDown = now;
                if (key == SDLK_s) remote.asleep = true;
                if (key == SDLK_i) remote.player=dial::Player{};
            }
        }
        remote.tick(now);
        dial::simulate(remote,now);
        draw(remote,now);
        lv_timer_handler();
        if (smoke) {
            lv_refr_now(display);
            if (!checkLabels(remote,now)) return 4;
            if (argc>2) {
                auto save=[&](const char* name) {
                    draw(remote,now);
                    lv_refr_now(display);
                    SDL_SaveBMP(surface,(std::string(argv[2])+"/"+name+".bmp").c_str());
                };
                save("player");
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
