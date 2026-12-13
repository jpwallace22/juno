#pragma once
#include <array>
#include <cstdint>

#include "core_time.h"
#include "dashboard.h"
#include "van_state.h"

/// The `glance` characteristic: a 31-byte little-endian summary for the watch complication, readable
/// with no session (docs/HUB-FIRST.md §3.3). An age of 0xFFFF means unknown (its fields are then 0).
namespace hub {

constexpr uint8_t kGlanceVersion = 1;
constexpr size_t kGlanceSize = 31;

struct GlanceFlags {
    bool serverConnected = false;
    bool watching = false;
    uint8_t unreadAlerts = 0;  // 0 until alerts have a read state (a later phase)
};

std::array<uint8_t, kGlanceSize> encodeGlance(const VanState& v, Millis now, uint32_t unixNow, GlanceFlags f,
                                              const PropaneTank& tank = {});

}  // namespace hub
