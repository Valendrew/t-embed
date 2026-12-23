#pragma once
#include <cstdint>
#include <esp_timer.h>

inline uint64_t millis_now() { return esp_timer_get_time() / 1000; }
void traceEvent(const char* event, int value=0, int detail=0);
