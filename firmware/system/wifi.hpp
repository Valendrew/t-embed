#pragma once
#include "setup.hpp"
#include "link.hpp"
#include "runtime.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../apps/spotify/timing.hpp"
#include "esp_wifi.h"
#include "esp_netif_sntp.h"
#include <atomic>

namespace dial {
inline std::atomic<unsigned> generation{0};
inline bool online() { return linkState==Link::Online; }

class Wifi {
    std::atomic<bool> stopped{true};
    uint64_t nextConnect=0, nextSignal=0;
    bool clockStarted=false, fullPower=false;
    static void event(void* arg,esp_event_base_t base,int32_t id,void* data) {
        auto& self=*static_cast<Wifi*>(arg);
        if (base==IP_EVENT) {
            traceEvent("wifi-up");
            linkState=Link::Online;
        } else if (id==WIFI_EVENT_STA_STOP) {
            linkState=Link::Offline;
            linkSignal=0;
            self.stopped=true;
        } else if (id==WIFI_EVENT_STA_DISCONNECTED) {
            traceEvent("wifi-down",static_cast<wifi_event_sta_disconnected_t*>(data)->reason);
            linkState=Link::Offline;
            linkSignal=0;
            ++generation;
        }
    }
public:
    void init() {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        esp_netif_create_default_wifi_sta();
        wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&init));
        ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,event,this));
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,event,this));
    }
    bool start(const Credentials& credentials) {
        // Drain events for the previous station before trusting a fresh GOT_IP.
        if (!stopped) {
            if (esp_wifi_stop()!=ESP_OK) return false;
            auto deadline=millis_now()+2000;
            while (!stopped && millis_now()<deadline) vTaskDelay(pdMS_TO_TICKS(20));
            if (!stopped) return false;
        }
        ++generation;
        wifi_config_t wifi{};
        if (credentials.ssid.empty() || credentials.ssid.size()>sizeof wifi.sta.ssid ||
            credentials.key.empty() || credentials.key.size()>=sizeof wifi.sta.password) return false;
        if (credentials.valid()) wifi.sta.threshold.authmode=WIFI_AUTH_WPA_PSK;
        memcpy(wifi.sta.ssid,credentials.ssid.data(),credentials.ssid.size());
        memcpy(wifi.sta.password,credentials.key.data(),credentials.key.size());
        linkState=Link::Connecting;
        if (esp_wifi_set_config(WIFI_IF_STA,&wifi)!=ESP_OK || esp_wifi_start()!=ESP_OK) {
            linkState=Link::Offline;
            return false;
        }
        stopped=false;
        fullPower=false;
        nextConnect=0;
        return true;
    }
    // Power saving makes larger Spotify replies time out, so use it only while asleep.
    void service(bool awake) {
        if (awake!=fullPower && esp_wifi_set_ps(awake?WIFI_PS_NONE:WIFI_PS_MIN_MODEM)==ESP_OK)
            fullPower=awake;
        auto now=millis_now();
        if (online()) {
            nextConnect=0;
            wifi_ap_record_t ap{};
            if (now>=nextSignal && esp_wifi_sta_get_ap_info(&ap)==ESP_OK) {
                linkSignal=smoothSignal(linkSignal,ap.rssi);
                linkChannel=ap.primary;
                nextSignal=now+2000;
            }
            if (!clockStarted) {
                esp_sntp_config_t ntp=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                clockStarted=esp_netif_sntp_init(&ntp)==ESP_OK;
            }
        } else if (!stopped && now>=nextConnect) {
            esp_wifi_connect();
            nextConnect=now+timing::reconnect;
        }
    }
    bool join(const Credentials& credentials) {
        if (!start(credentials)) return false;
        auto deadline=millis_now()+18000;
        while (!online() && millis_now()<deadline) {
            service(true);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        return online();
    }
};
}
