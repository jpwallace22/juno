#pragma once
#include <climits>
#include <cstdint>
#include <vector>

#include "core_time.h"
#include "ring.h"
#include "van_state.h"

/// One per-minute history row (docs/HUB.md, "History"). A reading older than its device's stale window
/// is recorded as unknown.
namespace hub {

constexpr int16_t kUnknown = INT16_MIN;

#pragma pack(push, 1)
struct Sample {
    int32_t upMin;          // minutes since boot; negative: before it (restored from the server)
    int16_t batterySoc;     // %
    int16_t batteryCentiV;  // V × 100
    int16_t batteryDeciA;   // A × 10, + charging
    int16_t solarW;
    int16_t solarYieldDaWh;  // Wh ÷ 10
    int16_t fridgeDeciF;     // °F × 10
    int16_t propaneMM;       // trusted level only
    int16_t heaterRoom;      // heater's unit
    uint8_t heaterState;     // Velit machine state; 0xFF unknown
    uint8_t heaterFlags;     // bit 0 thermostat, bit 1 on
    uint8_t dishState;       // starlink::State; 0xFF unknown / off
    int16_t dishLatencyMs;
    int16_t co2Ppm;    // the hub's CO2 sensor (new hub)
    int16_t fanSpeed;  // 0 stopped, 1-10
    uint8_t fanMode;   // fan::Mode; 0xFF unknown
};
#pragma pack(pop)

constexpr size_t kHistoryCapacity = 7 * 24 * 60;  // 7 days

Sample takeSample(const VanState& v, Millis now);

/// The fridge's lowest and highest over the last `windowMin` minutes of history (the fridge card's
/// 24-hour low and high: the hub's, so every screen shows the same). `at(i, out)` reads the i-th
/// newest sample. Each extreme: °F × 10 and the minute (since boot) it happened. Unknown if no reading.
struct FridgeExtreme {
    int16_t deciF = kUnknown;
    int32_t upMin = 0;
    bool known() const { return deciF != kUnknown; }
};
struct FridgeExtremes {
    FridgeExtreme low, high;
};
template <typename At>
FridgeExtremes fridgeExtremes(At at, size_t count, int32_t nowUpMin, int32_t windowMin = 24 * 60) {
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

/// One reading over the last day, for a card's sparkline: `points` buckets oldest first, each the average
/// of the known samples in it (kUnknown if none, e.g. before the hub booted: history isn't kept across
/// restarts), and the lowest and highest single sample. Bucketed by time, so gaps stay gaps.
/// `scale`: everything times this, for readings too small to average as whole numbers.
struct Series {
    std::vector<int16_t> points;
    int16_t lo = kUnknown, hi = kUnknown;
    bool known() const { return lo != kUnknown; }
};
template <typename At>
Series daySeries(At at, size_t count, int32_t nowUpMin, int16_t Sample::* field, size_t points = 48,
                 int32_t windowMin = 24 * 60, int scale = 1) {
    std::vector<int32_t> sum(points, 0), n(points, 0);
    Series out;
    Sample s;
    for (size_t i = 0; i < count && at(i, s); i++) {
        const int32_t ago = nowUpMin - s.upMin;
        if (ago >= windowMin) break;  // newest first: everything after is older
        if (ago < 0) continue;
        const int16_t v = s.*field;
        if (v == kUnknown) continue;
        const size_t b = points - 1 - size_t(uint64_t(ago) * points / windowMin);
        sum[b] += v, n[b]++;
        if (out.lo == kUnknown || v < out.lo) out.lo = v;
        if (out.hi == kUnknown || v > out.hi) out.hi = v;
    }
    if (out.known()) out.lo = int16_t(out.lo * scale), out.hi = int16_t(out.hi * scale);
    out.points.resize(points);
    for (size_t b = 0; b < points; b++)
        out.points[b] = n[b] ? int16_t((sum[b] * scale + n[b] * (scale > 1) / 2) / n[b]) : kUnknown;
    return out;
}

/// The day series the screens draw.
struct Day {
    Series battery, inside, solar, fridge, air, fan;  // %, heater's unit, W, °F × 10, CO2 ppm, speed × 10
};
template <typename At>
Day dayOf(At at, size_t count, int32_t nowUpMin) {
    return {daySeries(at, count, nowUpMin, &Sample::batterySoc),
            daySeries(at, count, nowUpMin, &Sample::heaterRoom),
            daySeries(at, count, nowUpMin, &Sample::solarW),
            daySeries(at, count, nowUpMin, &Sample::fridgeDeciF),
            daySeries(at, count, nowUpMin, &Sample::co2Ppm),
            daySeries(at, count, nowUpMin, &Sample::fanSpeed, 48, 24 * 60, 10)};
}

/// Restoring history after a restart (from the server, which keeps every minute the hub sent): puts
/// `older` (oldest first) ahead of what `ring` holds, keeping only rows older than its oldest; if that's
/// more than fits, the oldest go. `scratch` must hold ring.capacity() samples. Returns rows added.
size_t restoreOlder(Ring<Sample>& ring, const Sample* older, size_t n, Sample* scratch);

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
