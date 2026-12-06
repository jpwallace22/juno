#pragma once
#include <cstdint>

namespace hub {

/// Milliseconds since boot, 64-bit so it never wraps (Arduino's 32-bit millis() wraps after 49.7 days).
/// On the hub this comes from esp_timer; in tests it's a simulated clock.
using Millis = uint64_t;

constexpr Millis kSecond = 1000, kMinute = 60 * kSecond, kHour = 60 * kMinute, kDay = 24 * kHour;

}  // namespace hub
