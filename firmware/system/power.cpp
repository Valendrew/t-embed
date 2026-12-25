#include "power.hpp"
#include "runtime.hpp"
#include "../apps/spotify/timing.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <type_traits>
#include "driver/rtc_io.h"
#include "esp_attr.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"

namespace dial::power {
namespace {
constexpr gpio_num_t controls[]={GPIO_NUM_0,GPIO_NUM_4,GPIO_NUM_5,GPIO_NUM_6};
constexpr gpio_num_t peripherals=GPIO_NUM_15, backlight=GPIO_NUM_21;

// Kept in RTC memory: it survives deep sleep and a USB reset, but not a flat battery.
struct Record {
    uint32_t magic;
    uint32_t naps, napMs, sleptMs, wakes, byRadio, byTimer, byControl, byOther;
    int napEnd, napPins;
    Battery napBefore, napAfter;
    uint32_t deeps, unexpected;
    bool active, test;
    int64_t entered, left;
    int cause, reset, armed, pins;
    Battery deepBefore, deepAfter;
};
constexpr uint32_t magic=0x534c5031;
static_assert(std::is_trivially_default_constructible<Record>::value);
RTC_NOINIT_ATTR Record record;

Sensors sensors;
bool measureWake=false;
std::atomic<bool> test{false};
TaskHandle_t mainTask;
// Written by the idle task and interrupts only while napping.
volatile bool napping=false, touched=false;
volatile uint64_t sleptUs;

void IRAM_ATTR touch() {
    touched=true;
    BaseType_t wake=pdFALSE;
    vTaskNotifyGiveFromISR(mainTask,&wake);
    if (wake) portYIELD_FROM_ISR();
}
void onControl(void*) {
    // The level stays active, so the interrupt must stop until the next nap.
    for (auto pin:controls) gpio_intr_disable(pin);
    touch();
}
// Runs in the idle task inside a critical section: count, never block.
esp_err_t afterSleep(int64_t us,void*) {
    if (!napping || us<=0) return ESP_OK;
    sleptUs=sleptUs+us;
    record.wakes++;
    auto causes=esp_sleep_get_wakeup_causes();
    if (causes&BIT(ESP_SLEEP_WAKEUP_GPIO)) {
        record.byControl++;
        // A quick click can end before its interrupt runs.
        touched=true;
        vTaskNotifyGiveFromISR(mainTask,nullptr);
    } else if (causes&BIT(ESP_SLEEP_WAKEUP_WIFI)) record.byRadio++;
    else if (causes&BIT(ESP_SLEEP_WAKEUP_TIMER)) record.byTimer++;
    else record.byOther++;
    return ESP_OK;
}
void arm() {
    touched=false;
    ulTaskNotifyTake(pdTRUE,0);
    for (auto pin:controls) {
        // Wake on any change from the resting level.
        ESP_ERROR_CHECK(gpio_wakeup_enable(pin,gpio_get_level(pin)?GPIO_INTR_LOW_LEVEL:GPIO_INTR_HIGH_LEVEL));
        ESP_ERROR_CHECK(gpio_intr_enable(pin));
    }
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
}
int disarm() {
    int changed=0;
    for (auto pin:controls) {
        gpio_intr_disable(pin);
        if (!gpio_get_level(pin)) changed|=1<<pin;
        gpio_wakeup_disable(pin);
        gpio_set_intr_type(pin,GPIO_INTR_DISABLE);
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    return changed;
}
}

bool begin() {
    if (record.magic!=magic) { record={}; record.magic=magic; }
    auto cause=esp_sleep_get_wakeup_cause();
    if (record.active) {
        record.active=false;
        record.left=time(nullptr);
        record.cause=cause;
        record.reset=esp_reset_reason();
        record.pins=cause==ESP_SLEEP_WAKEUP_EXT1?int(esp_sleep_get_ext1_wakeup_status()):0;
        if (cause!=ESP_SLEEP_WAKEUP_EXT1 && !(record.test && cause==ESP_SLEEP_WAKEUP_TIMER)) record.unexpected++;
        measureWake=true;
        for (auto pin:controls) rtc_gpio_deinit(pin);
    }
    // Set the levels before releasing the pads that deep sleep held.
    for (auto pin:{peripherals,backlight}) {
        gpio_set_level(pin,pin==peripherals);
        gpio_set_direction(pin,GPIO_MODE_OUTPUT);
        gpio_hold_dis(pin);
    }
    return cause==ESP_SLEEP_WAKEUP_EXT1;
}

void ready(const Sensors& next) {
    sensors=next;
    mainTask=xTaskGetCurrentTaskHandle();
    if (measureWake) record.deepAfter=sensors.battery();
    // Light sleep would otherwise float the backlight, power, display and gauge pins.
    for (int pin:{8,9,10,11,12,13,15,16,18,21,41,44}) gpio_sleep_sel_dis(gpio_num_t(pin));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    for (auto pin:controls) {
        ESP_ERROR_CHECK(gpio_intr_disable(pin));
        ESP_ERROR_CHECK(gpio_isr_handler_add(pin,onControl,nullptr));
        // Adding a handler enables the interrupt.
        ESP_ERROR_CHECK(gpio_intr_disable(pin));
    }
    esp_pm_sleep_cbs_register_config_t callbacks{};
    callbacks.exit_cb=afterSleep;
    ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&callbacks));
}

End nap(uint64_t lastInput,bool testing) {
    auto started=millis_now();
    record.naps++;
    record.wakes=record.byRadio=record.byTimer=record.byControl=record.byOther=0;
    record.napBefore=sensors.battery();
    bool powered=sensors.charger()==1;
    auto nextBattery=started+timing::asleepBattery;
    sleptUs=0;
    // Each short wake-up would otherwise show the computer a new USB device until it gives up.
    // The charger check notices a cable instead.
    usb_serial_jtag_ll_phy_enable_pad(false);
    arm();
    napping=true;
    auto end=End::None;
    while (end==End::None) {
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(timing::asleepCheck));
        auto now=millis_now();
        bool power=sensors.charger()==1;
        if (touched) end=End::Control;
        else if (testing) { if (now-started>=timing::testNap) end=End::Test; }
        else if (power && !powered) end=End::Charger;
        else if (now-lastInput>=timing::deepSleep) end=End::Timeout;
        powered=power;
        if (now>=nextBattery) {
            auto b=sensors.battery();
            traceEvent("battery",b.percent,b.millivolts);
            nextBattery=now+timing::asleepBattery;
        }
    }
    napping=false;
    record.napPins=disarm();
    usb_serial_jtag_ll_phy_enable_pad(true);
    record.napMs=millis_now()-started;
    record.sleptMs=sleptUs/1000;
    record.napEnd=int(end);
    record.napAfter=sensors.battery();
    traceEvent("light-sleep",record.sleptMs/1000,record.napMs/1000);
    return end;
}

void deepSleep(bool testing) {
    record.deepBefore=sensors.battery();
    esp_wifi_stop();
    // Hold the backlight and the unused peripherals off while the chip is down.
    gpio_set_level(backlight,0);
    gpio_set_level(peripherals,0);
    gpio_hold_en(backlight);
    gpio_hold_en(peripherals);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_ON);
    for (auto pin:controls) {
        rtc_gpio_init(pin);
        rtc_gpio_set_direction(pin,RTC_GPIO_MODE_INPUT_ONLY);
        rtc_gpio_pulldown_dis(pin);
        rtc_gpio_pullup_en(pin);
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    uint64_t mask=0;
    // A pin that rests low would wake the board at once.
    for (auto pin:controls) if (rtc_gpio_get_level(pin)) mask|=1ULL<<pin;
    if (mask) esp_sleep_enable_ext1_wakeup_io(mask,ESP_EXT1_WAKEUP_ANY_LOW);
    // Never sleep without a way back.
    if (testing || !mask) esp_sleep_enable_timer_wakeup((testing?timing::testDeep:timing::deepSleep)*1000ULL);
    record.deeps++;
    record.armed=int(mask);
    record.test=testing;
    record.entered=time(nullptr);
    record.active=true;
    esp_deep_sleep_start();
}

void requestTest() { test=true; }
bool testRequested() { return test.exchange(false); }

std::string report() {
    char line[200];
    auto& r=record;
    snprintf(line,sizeof line,"SLEEP light %lu %lu %lu %lu %lu %lu %lu %lu %d %d %d %d %d %d\n",
        (unsigned long)r.naps,(unsigned long)r.napMs,(unsigned long)r.sleptMs,(unsigned long)r.wakes,
        (unsigned long)r.byRadio,(unsigned long)r.byTimer,(unsigned long)r.byControl,(unsigned long)r.byOther,
        r.napEnd,r.napPins,r.napBefore.percent,r.napBefore.millivolts,r.napAfter.percent,r.napAfter.millivolts);
    std::string out=line;
    snprintf(line,sizeof line,"SLEEP deep %lu %lu %lld %d %d %d %d %d %d %d %d\n",
        (unsigned long)r.deeps,(unsigned long)r.unexpected,(long long)(r.left-r.entered),r.cause,r.reset,r.armed,r.pins,
        r.deepBefore.percent,r.deepBefore.millivolts,r.deepAfter.percent,r.deepAfter.millivolts);
    out+=line;
    // What held the chip awake, as totals since this boot.
    char* text=nullptr;
    size_t size=0;
    if (auto stream=open_memstream(&text,&size)) {
        esp_pm_dump_locks(stream);
        fclose(stream);
        std::string locks(text?text:"",size);
        free(text);
        for (size_t at=0;at<locks.size();) {
            auto next=locks.find('\n',at);
            if (next==std::string::npos) next=locks.size();
            if (next>at) out+="SLEEP lock "+locks.substr(at,next-at)+"\n";
            at=next+1;
        }
    }
    return out+"SLEEP END\n";
}
}
