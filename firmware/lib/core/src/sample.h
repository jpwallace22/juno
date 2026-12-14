#pragma once
#include <climits>
#include <cstdint>

#include "core_time.h"
#include "van_state.h"

/// One per-minute history row (docs/HUB.md §5.5). A reading older than its device's stale window
/// is recorded as unknown.
namespace hub {

constexpr int16_t kUnknown = INT16_MIN;

#pragma pack(push, 1)
struct Sample {
    uint32_t upMin;          // minutes since boot (8,000 years before it wraps)
    int16_t batterySoc;      // %
    int16_t batteryCentiV;   // V × 100
    int16_t batteryDeciA;    // A × 10, + charging
    int16_t solarW;
    int16_t solarYieldDaWh;  // Wh ÷ 10
    int16_t fridgeDeciF;     // °F × 10
    int16_t propaneMM;       // trusted level only
    int16_t heaterRoom;      // heater's unit
    uint8_t heaterState;     // Velit machine state; 0xFF unknown
    uint8_t heaterFlags;     // bit 0 thermostat, bit 1 on
    uint8_t dishState;       // starlink::State; 0xFF unknown / off
    int16_t dishLatencyMs;
};
#pragma pack(pop)

constexpr size_t kHistoryCapacity = 7 * 24 * 60;  // 7 days

Sample takeSample(const VanState& v, Millis now);

/// The fridge's lowest and highest over the last `windowMin` minutes of history (the fridge card's
/// 24-hour low and high: the hub's, so every screen shows the same). `at(i, out)` reads the i-th
/// newest sample. Each extreme: °F × 10 and the minute (since boot) it happened. Unknown if no reading.
struct FridgeExtreme {
    int16_t deciF = kUnknown;
    uint32_t upMin = 0;
    bool known() const { return deciF != kUnknown; }
};
struct FridgeExtremes {
    FridgeExtreme low, high;
};
template <typename At>
FridgeExtremes fridgeExtremes(At at, size_t count, uint32_t nowUpMin, uint32_t windowMin = 24 * 60) {
    FridgeExtremes e;
    Sample s;
    for (size_t i = 0; i < count && at(i, s); i++) {
        if (nowUpMin - s.upMin >= windowMin) break;  // newest first: everything after is older
        if (s.fridgeDeciF == kUnknown) continue;
        if (!e.low.known() || s.fridgeDeciF < e.low.deciF) e.low = {s.fridgeDeciF, s.upMin};
        if (!e.high.known() || s.fridgeDeciF > e.high.deciF) e.high = {s.fridgeDeciF, s.upMin};
    }
    return e;
}

/// True once per new minute (never in minute 0, before any readings).
class MinuteClock {
public:
    bool due(Millis now) {
        const uint64_t minute = now / kMinute;
        if (minute == 0 || minute == last_) return false;
        last_ = minute;
        return true;
    }

private:
    uint64_t last_ = UINT64_MAX;
};

}  // namespace hub
