#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include <ctime>
#include <cstring>
#include "network.hpp"
#include "../apps/agents/reader.hpp"
#include "nvs_flash.h"
#include "esp_pm.h"
#include "esp_system.h"
#include "screen.hpp"
#include "../system/power.hpp"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "freertos/semphr.h"
#include "lvgl.h"

namespace {
esp_lcd_panel_handle_t panel;
esp_lcd_panel_io_handle_t handle;
SemaphoreHandle_t flushed;
// Keep a 33-pixel title in one SPI transfer when LVGL invalidates its row.
DMA_ATTR uint16_t pixels[320 * 34];

void output(gpio_num_t pin, int level) {
    ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(pin, level));
}

void display() {
    output(GPIO_NUM_15, 1);
    output(GPIO_NUM_21, 0);
    output(GPIO_NUM_12, 1);
    output(GPIO_NUM_13, 1);
    output(GPIO_NUM_44, 1);
    spi_bus_config_t bus{};
    bus.sclk_io_num = 11;
    bus.mosi_io_num = 9;
    bus.miso_io_num = 10;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = sizeof pixels;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    flushed = xSemaphoreCreateBinary();
    esp_lcd_panel_io_spi_config_t io{};
    io.dc_gpio_num = 16;
    io.cs_gpio_num = 41;
    io.pclk_hz = 40000000;
    io.lcd_cmd_bits = io.lcd_param_bits = 8;
    io.trans_queue_depth = 2;
    io.on_color_trans_done = [](esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
        BaseType_t wake = pdFALSE;
        xSemaphoreGiveFromISR(flushed, &wake);
        return wake == pdTRUE;
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io, &handle));
    esp_lcd_panel_dev_config_t cfg{};
    cfg.reset_gpio_num = -1;
    cfg.bits_per_pixel = 16;
    cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(handle, &cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 0, 35));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    lv_init();
    lv_tick_set_cb([] { return uint32_t(millis_now()); });
    auto lcd = lv_display_create(320, 170);
    lv_display_set_buffers(lcd, pixels, nullptr, sizeof pixels, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(lcd, [](lv_display_t* d, const lv_area_t* a, uint8_t* buf) {
        lv_draw_sw_rgb565_swap(buf, lv_area_get_size(a));
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2+1, a->y2+1, buf));
        xSemaphoreTake(flushed, portMAX_DELAY);
        lv_display_flush_ready(d);
    });
    output(GPIO_NUM_21, 1);
}

i2c_master_dev_handle_t gauge, charger;
void initGauge() {
    i2c_master_bus_config_t bus{};
    bus.i2c_port=I2C_NUM_0;
    bus.sda_io_num=GPIO_NUM_8;
    bus.scl_io_num=GPIO_NUM_18;
    bus.clk_source=I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt=7;
    bus.flags.enable_internal_pullup=true;
    i2c_master_bus_handle_t handle;
    if (i2c_new_master_bus(&bus,&handle)!=ESP_OK) return;
    i2c_device_config_t dev{};
    dev.device_address=0x55;
    dev.scl_speed_hz=100000;
    i2c_master_bus_add_device(handle,&dev,&gauge);
    dev.device_address=0x6b;
    i2c_master_bus_add_device(handle,&dev,&charger);
}
// BQ27220 standard commands, little-endian words (TI SLUUBD4A, table 2-1).
int gaugeWord(uint8_t reg,int maximum) {
    uint8_t bytes[2]{};
    if (!gauge || i2c_master_transmit_receive(gauge,&reg,1,bytes,2,30)!=ESP_OK) return -1;
    int value=bytes[0] | (bytes[1]<<8);
    return value<=maximum?value:-1;
}
int battery() { return gaugeWord(0x2c,100); }
int batteryMillivolts() { return gaugeWord(0x08,6000); }
// BQ25896 register 0x0B, bit 2: external power is good.
int externalPower() {
    uint8_t reg=0x0b, status=0;
    if (!charger || i2c_master_transmit_receive(charger,&reg,1,&status,1,30)!=ESP_OK) return -1;
    return status>>2&1;
}

struct Key {
    gpio_num_t pin;
    bool raw = false, down = false;
    uint64_t changed = 0;
    bool read(uint64_t now) {
        bool level = !gpio_get_level(pin);
        if (raw != level) { raw = level; changed = now; }
        if (raw != down && now - changed >= dial::timing::debounce) {
            down = raw;
        }
        return down;
    }
};

nvs_handle_t preferences;
bool saveTimeout(uint8_t n) {
    return nvs_set_u8(preferences,"timeout",n)==ESP_OK && nvs_commit(preferences)==ESP_OK;
}

pcnt_unit_handle_t encoder;
int consumed=0;
bool realign=false;
int restA=1, restB=1;
void startEncoder() {
    ESP_ERROR_CHECK(pcnt_unit_enable(encoder));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(encoder));
    ESP_ERROR_CHECK(pcnt_unit_start(encoder));
    consumed=0;
}
// The enabled counter holds a power lock that blocks light sleep.
void stopEncoder() {
    restA=gpio_get_level(GPIO_NUM_4);
    restB=gpio_get_level(GPIO_NUM_5);
    ESP_ERROR_CHECK(pcnt_unit_stop(encoder));
    ESP_ERROR_CHECK(pcnt_unit_disable(encoder));
    realign=true;
}
void initEncoder() {
    pcnt_unit_config_t config{};
    config.high_limit=30000;
    config.low_limit=-30000;
    config.flags.accum_count=true;
    ESP_ERROR_CHECK(pcnt_new_unit(&config,&encoder));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(encoder,config.high_limit));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(encoder,config.low_limit));
    pcnt_glitch_filter_config_t filter{};
    filter.max_glitch_ns=1000;
    ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(encoder,&filter));
    // Clockwise on the CC1101 is the reverse of the original GPIO table.
    for (int edge : {4,5}) {
        pcnt_chan_config_t pins{};
        pins.edge_gpio_num=edge;
        pins.level_gpio_num=9-edge;
        pcnt_channel_handle_t channel;
        ESP_ERROR_CHECK(pcnt_new_channel(encoder,&pins,&channel));
        auto inc=PCNT_CHANNEL_EDGE_ACTION_INCREASE, dec=PCNT_CHANNEL_EDGE_ACTION_DECREASE;
        ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channel,edge==4?inc:dec,edge==4?dec:inc));
        ESP_ERROR_CHECK(pcnt_channel_set_level_action(channel,PCNT_CHANNEL_LEVEL_ACTION_INVERSE,
                                                       PCNT_CHANNEL_LEVEL_ACTION_KEEP));
    }
    startEncoder();
}
int rotation(uint64_t now) {
    static int last=0;
    static uint64_t moved=0;
    int count=0;
    ESP_ERROR_CHECK(pcnt_unit_get_count(encoder,&count));
    if (count!=last) { last=count; moved=now; }
    // The turn that wakes the board loses edges. Count from the detent where the dial settles.
    if (realign && now-moved>=100 && gpio_get_level(GPIO_NUM_4)==restA && gpio_get_level(GPIO_NUM_5)==restB) {
        consumed=count;
        realign=false;
    }
    int steps=(count-consumed)/4;
    consumed+=4*steps;
    return steps;
}
}

extern "C" void app_main() {
    bool woken=dial::power::begin();
    traceEvent("boot",esp_reset_reason());
    esp_pm_config_t pm{};
    pm.max_freq_mhz=CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    pm.min_freq_mhz=80;
    pm.light_sleep_enable=true;
    ESP_ERROR_CHECK(esp_pm_configure(&pm));
    display();
    for (auto pin : {GPIO_NUM_0, GPIO_NUM_4, GPIO_NUM_5, GPIO_NUM_6}) {
        ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_INPUT));
        ESP_ERROR_CHECK(gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY));
    }
    initEncoder();
    initGauge();
    dial::power::ready({[] { return dial::power::Battery{battery(),batteryMillivolts()}; },externalPower});
    images=xQueueCreate(3,sizeof(dial::Row*));
    imagesFailed=xQueueCreate(1,sizeof(std::string*));
    covers=xQueueCreate(1,sizeof(dial::Cover*));
    requests=xQueueCreate(1,sizeof(dial::Job*));
    updates=xQueueCreate(1,sizeof(dial::Player*));
    listings=xQueueCreate(1,sizeof(dial::Listing*));
    metadataRequests=xQueueCreate(1,sizeof(dial::Row*));
    metadataResults=xQueueCreate(1,sizeof(dial::Row*));
    bool fetching=false;
    dial::Shell shell;
    auto& app=shell.spotify;
    uint8_t timeout;
    if (nvs_flash_init()==ESP_OK && nvs_open("system",NVS_READWRITE,&preferences)==ESP_OK &&
        nvs_get_u8(preferences,"timeout",&timeout)==ESP_OK) shell.restore(timeout);
    shell.saveTimeout=saveTimeout;
    Key knob{GPIO_NUM_0}, button{GPIO_NUM_6};
    setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);
    tzset();
    xTaskCreate(network,"spotify",20480,nullptr,4,&networkTask);
    uint64_t redraw=0, gaugeAt=0;
    shell.lastInput=millis_now();
    shell.asleep=woken;
    bool testing=false;
    while (true) {
        auto now=millis_now();
        dial::Player* player;
        if (xQueueReceive(updates,&player,0)) {
            app.update(std::move(*player)); delete player;
            if (shell.visible()) redraw=0;
        }
        dial::Cover* cover;
        if (xQueueReceive(covers,&cover,0)) {
            if (cover->url==app.player.image) { app.cover.reset(cover); if (shell.visible()) redraw=0; }
            else delete cover;
        }
        dial::Listing* list;
        if (xQueueReceive(listings,&list,0)) {
            app.result(std::move(*list),now); delete list;
            if (shell.visible()) redraw=0;
        }
        dial::Row* metadata=nullptr;
        if (xQueueReceive(metadataResults,&metadata,0)) {
            app.metadata(*metadata); delete metadata; fetching=false; if (shell.visible()) redraw=0;
        }
        int turn=rotation(now);
        bool knobDown=knob.read(now), buttonDown=button.read(now);
        if (woken) {
            // The gesture that wakes the board does nothing else, so let its press settle first.
            vTaskDelay(pdMS_TO_TICKS(dial::timing::debounce+3));
            now=millis_now();
            knobDown=knob.read(now);
            buttonDown=button.read(now);
            turn=1;
            woken=false;
        }
        bool changed=turn || knobDown!=shell.dial.down || buttonDown!=shell.side.down;
        auto previous=shell.screen;
        shell.input(turn,knobDown,buttonDown,now,usb_serial_jtag_is_connected());
        if (dial::power::testRequested()) shell.asleep=testing=true;
        if (changed || previous!=shell.screen) redraw=0;
        artworkView=app.artworkView;
        hidden=!shell.visible();
        if (shell.refresh) { refreshPlayback=true; shell.refresh=false; }
        shell.network=dial::linkState.load();
        shell.signal=dial::linkSignal;
        shell.channel=dial::linkChannel;
        bool agentsOpen=!shell.asleep && shell.screen==dial::Screen::Agents;
        if (agentsOpen && !dial::agents::foreground) {
            shell.monitor.open(now);
            ++dial::agents::opened;
        }
        dial::agents::foreground=agentsOpen;
        dial::agents::systemsVisible=!shell.asleep && shell.screen==dial::Screen::Systems;
        if (dial::agents::receive(shell.machines) && dial::agents::systemsVisible) redraw=0;
        dial::agents::Snapshot snapshot;
        if (dial::agents::receive(snapshot)) {
            shell.monitor.update(std::move(snapshot));
            if (dial::agents::foreground) redraw=0;
        }
        if (sleeping.exchange(shell.asleep)!=shell.asleep) {
            traceEvent(shell.asleep?"sleep":"wake",battery());
            if (shell.asleep) {
                output(GPIO_NUM_21,0);
                ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel,false));
                ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(handle,0x10,nullptr,0)); // ST7789 SLPIN
                stopEncoder();
                auto end=dial::power::nap(shell.lastInput,testing);
                if (end==dial::power::End::Timeout || end==dial::power::End::Test) dial::power::deepSleep(testing);
                startEncoder();
                testing=false;
                woken=true;
                continue;
            } else {
                xTaskNotifyGive(networkTask);
                ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(handle,0x11,nullptr,0)); // SLPOUT
                vTaskDelay(pdMS_TO_TICKS(120));
                ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel,true));
                lv_obj_invalidate(lv_screen_active());
                output(GPIO_NUM_21,1);
            }
            redraw=0;
        }
        auto before=app.expired;
        app.tick(now);
        if (before!=app.expired) traceEvent("expired",app.expired-before);
        if (!fetching && shell.visible() && app.jobs.empty()) {
            if (auto row=app.visibleMetadata()) {
                auto copy=new dial::Row(*row);
                if (xQueueSend(metadataRequests,&copy,0)) { fetching=true; row->fetched=true; }
                else delete copy;
            }
        }
        if (!app.jobs.empty() && readyForJob.exchange(false)) {
            auto job=new dial::Job(std::move(app.jobs.front())); app.jobs.pop_front();
            if (!xQueueSend(requests,&job,0)) delete job;
        }
        jobsWaiting=!app.jobs.empty();
        if (!shell.asleep && now>=redraw) {
            if (now>=gaugeAt) {
                shell.battery=battery();
                traceEvent("battery",shell.battery,batteryMillivolts());
                gaugeAt=now+30000;
            }
            auto epoch=time(nullptr);
            if (epoch>1700000000) {
                struct tm local{};
                localtime_r(&epoch,&local);
                char buf[12]; strftime(buf,sizeof buf,"%H:%M",&local);
                shell.clock=buf;
            }
            draw(shell,now);
            redraw=now+200;
        }
        if (!shell.asleep) lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
