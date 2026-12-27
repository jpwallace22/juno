#pragma once
#include <array>
#include <cstdint>

#include "core_time.h"
#include "dashboard.h"
#include "van_state.h"

/// The `glance` characteristic: a 34-byte little-endian summary for the watch's complication and the iPhone's widget, readable
/// with no session (docs/MESSAGES.md, "Glance"). An age of 0xFFFF means unknown (its fields are then 0).
namespace hub {

constexpr uint8_t kGlanceVersion = 1;
constexpr size_t kGlanceSize = 34;

struct GlanceFlags {
    bool serverConnected = false;
    bool watching = false;
};

std::array<uint8_t, kGlanceSize> encodeGlance(const VanState& v, Millis now, uint32_t unixNow, GlanceFlags f,
                                              const PropaneTank& tank = {});

}  // namespace hub
