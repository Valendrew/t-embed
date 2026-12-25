#pragma once
#include "app.hpp"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "../../system/runtime.hpp"
#include <atomic>

inline QueueHandle_t requests, updates, listings;
inline std::atomic<bool> sleeping{false};
inline TaskHandle_t networkTask;
void network(void*);
inline QueueHandle_t images, covers, imagesFailed;
inline std::atomic<bool> readyForJob{false}, jobsWaiting{false};
inline QueueHandle_t metadataRequests, metadataResults;
inline std::atomic<bool> artworkView{false};
inline std::atomic<bool> hidden{false}, refreshPlayback{false};
