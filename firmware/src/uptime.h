#pragma once
#include <esp_timer.h>

#include "core_time.h"

namespace hub {
/// Milliseconds since boot from the 64-bit esp_timer (never wraps, unlike millis()).
inline Millis nowMs() { return Millis(esp_timer_get_time() / 1000); }
}  // namespace hub
