#pragma once
#include "../../system/shell.hpp"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <esp_timer.h>
#include <atomic>

inline uint64_t millis_now() { return esp_timer_get_time() / 1000; }
inline QueueHandle_t requests, updates, listings;
inline std::atomic<bool> sleeping{false};
void network(void*);
inline QueueHandle_t images, covers, imagesFailed;
inline std::atomic<bool> readyForJob{false}, jobsWaiting{false};
inline QueueHandle_t metadataRequests, metadataResults;
void traceEvent(const char* event, int value=0, int detail=0);
inline std::atomic<bool> artworkView{false};
inline std::atomic<bool> hidden{false}, refreshPlayback{false};
inline std::atomic<dial::Link> linkState{dial::Link::Unconfigured};
