#pragma once
#include <algorithm>
#include <cstdlib>

#include "fanlink.h"

namespace board {

/// Whether a report is worth sending at once, not at the next second: a press done, the Auto light, or the fan drawing
/// noticeably more or less than when the hub was last told (it started, stopped or changed speed).
/// A tenth: more than it wobbles, and more than the hub lets pass as settled (firmware/lib/core/src/fan.cpp).
inline bool news(const fanlink::Report& now, const fanlink::Report& told) {
    constexpr int kLeast = 200;  // of 2.5 µV: 0.05 A, a third of what the slowest speed takes
    const int change = std::abs(now.shunt - told.shunt);
    return now.lastPress != told.lastPress || now.autoLight != told.autoLight || now.wifi != told.wifi ||
           now.trial != told.trial || now.sensor != told.sensor ||
           change >= std::max(kLeast, std::abs(told.shunt) / 10);
}

}  // namespace board
