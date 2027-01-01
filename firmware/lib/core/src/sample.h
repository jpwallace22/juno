#pragma once
#include <climits>
#include <cstdint>
#include <optional>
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
    int16_t solarYieldDaWh;  // the charger's own count, Wh ÷ 10
    int16_t fridgeDeciF;     // °F × 10
    int16_t propaneMM;       // trusted level only
    int16_t heaterRoom;      // heater's unit
    uint8_t heaterState;     // Velit machine state; 0xFF unknown
    uint8_t heaterFlags;     // bit 0 thermostat, bit 1 on
    uint8_t dishState;       // starlink::State; 0xFF unknown / off
    int16_t dishLatencyMs;
    int16_t co2Ppm;        // the hub's CO2 sensor (new hub)
    int16_t fanSpeed;      // 0 stopped, 1-10
    uint8_t fanMode;       // fan::Mode; 0xFF unknown
    uint8_t chargerState;  // Victron's number, 3 bulk; 0xFF unknown
    int16_t dishDeciW;     // W × 10, the average of its latest 15 minutes read
    int16_t fanDeciW;      // W × 10
};
#pragma pack(pop)

constexpr size_t kHistoryCapacity = 7 * 24 * 60;  // 7 days

Sample takeSample(const VanState& v, Millis now);

/// What everything in the van used in that minute, W: solar's watts less those going into the battery, which only solar
/// charges. Kept as it is when a little below 0: the two aren't read at the same instant, and it evens out over a day.
std::optional<int> usedW(const Sample& s);

/// The day the lows, highs and totals are for: local midnight to midnight. `from`: its first minute, counted as in Sample.
struct DaySpan {
    int32_t from = 0, minutes = 0;              // 23 or 25 hours long when the clocks change
    int64_t startsAt = 0, endsAt = 0;           // Unix seconds
    int32_t fiveAm = 0;                         // its first minute from 5 AM on, counted the same way
    bool known() const { return minutes > 0; }  // not until the hub knows the time
    bool has(int32_t upMin) const { return upMin >= from && upMin - from < minutes; }
};
/// Today, by the time zone set (TZ). `now`: Unix seconds; `upS`: seconds since boot.
DaySpan today(int64_t now, int64_t upS);

/// The fridge's lowest and highest in a day: the hub's, so every screen shows the same. `at(i, out)` reads the i-th newest
/// sample. Each extreme: °F × 10 and the minute (since boot) it happened. Unknown if no reading.
struct FridgeExtreme {
    int16_t deciF = kUnknown;
    int32_t upMin = 0;
    bool known() const { return deciF != kUnknown; }
};
struct FridgeExtremes {
    FridgeExtreme low, high;
};
template <typename At>
FridgeExtremes fridgeExtremes(At at, size_t count, const DaySpan& day) {
    FridgeExtremes e;
    Sample s;
    for (size_t i = 0; i < count && at(i, s) && s.upMin >= day.from; i++) {  // newest first
        if (!day.has(s.upMin) || s.fridgeDeciF == kUnknown) continue;
        if (!e.low.known() || s.fridgeDeciF < e.low.deciF) e.low = {s.fridgeDeciF, s.upMin};
        if (!e.high.known() || s.fridgeDeciF > e.high.deciF) e.high = {s.fridgeDeciF, s.upMin};
    }
    return e;
}

/// One reading for a card: `points`, its last 24 hours for the sparkline, in buckets oldest first, each the average of the
/// known samples in it (kUnknown if none), by time, so gaps stay gaps; and the lowest and highest single sample today.
/// `scale`: everything times this, for readings too small to average as whole numbers.
struct Series {
    std::vector<int16_t> points;
    int16_t lo = kUnknown, hi = kUnknown;
    int64_t endsAt = 0;  // Unix time of the graph's right edge; 0 until the hub knows the time
    bool known() const { return lo != kUnknown; }
    bool drawn() const {
        for (int16_t p : points)
            if (p != kUnknown) return true;
        return false;
    }
};
template <typename At>
Series daySeries(At at, size_t count, int32_t nowUpMin, const DaySpan& today, int16_t Sample::* field,
                 size_t points = 48, int scale = 1) {
    constexpr int32_t kWindow = 24 * 60;
    std::vector<int32_t> sum(points, 0), n(points, 0);
    Series out;
    Sample s;
    for (size_t i = 0; i < count && at(i, s); i++) {  // newest first
        const int32_t ago = nowUpMin - s.upMin;
        const bool isToday = today.has(s.upMin);
        if (ago >= kWindow && !isToday) break;  // the day the clocks go back is longer than the graph
        const int16_t v = s.*field;
        if (ago < 0 || v == kUnknown) continue;
        if (ago < kWindow) {
            const size_t b = points - 1 - size_t(uint64_t(ago) * points / kWindow);
            sum[b] += v, n[b]++;
        }
        if (!isToday) continue;
        if (out.lo == kUnknown || v < out.lo) out.lo = v;
        if (out.hi == kUnknown || v > out.hi) out.hi = v;
    }
    if (out.known()) out.lo = int16_t(out.lo * scale), out.hi = int16_t(out.hi * scale);
    out.points.resize(points);
    for (size_t b = 0; b < points; b++)
        out.points[b] = n[b] ? int16_t((sum[b] * scale + n[b] * (scale > 1) / 2) / n[b]) : kUnknown;
    return out;
}

/// Today's solar for its card's background: half-hour averages from 5 AM to 9 PM. In June the far north has a little sun after that, left out.
/// Each point is always the same time of day. Unknown: no reading, or still to come; so all of it is at midnight.
/// Empty until the hub knows the time.
struct SolarToday {
    static constexpr int32_t kSlots = 32, kSlotMin = 30;
    std::vector<int16_t> points;  // W
    int top = 0;  // W: the graph's height, the most in the history kept (7 days), so a dull day looks dull
};
/// However little the panels made all week, noise stays flat.
constexpr int kSolarTopLeast = 50;
template <typename At>
SolarToday solarToday(At at, size_t count, const DaySpan& today) {
    SolarToday out;
    if (!today.known()) return out;
    std::vector<int32_t> sum(SolarToday::kSlots, 0), n(SolarToday::kSlots, 0);
    out.top = kSolarTopLeast;
    Sample s;
    for (size_t i = 0; i < count && at(i, s); i++) {
        if (s.solarW == kUnknown) continue;
        out.top = std::max<int>(out.top, s.solarW);
        const int32_t in = s.upMin - today.fiveAm;
        if (in < 0 || in >= SolarToday::kSlots * SolarToday::kSlotMin) continue;
        sum[in / SolarToday::kSlotMin] += s.solarW, n[in / SolarToday::kSlotMin]++;
    }
    for (int32_t b = 0; b < SolarToday::kSlots; b++) out.points.push_back(n[b] ? int16_t(sum[b] / n[b]) : kUnknown);
    return out;
}

/// What solar collected in a day, from the charger's own count. The charger starts that again some hours after the last sun
/// (docs/DEVICES.md), not at midnight, so this adds up how much it rose. Fed oldest first, from before the day.
class SolarDay {
public:
    void before(int32_t upMin, int16_t daWh) { last_ = daWh, lastMin_ = upMin; }
    void during(int32_t upMin, int16_t daWh);
    std::optional<int> wh() const { return any_ ? std::optional<int>(sum_ * 10) : std::nullopt; }

private:
    int32_t sum_ = 0, lastMin_ = 0;
    int16_t last_ = kUnknown;
    bool any_ = false;
};
/// A night without readings this long: the charger has started again.
constexpr int32_t kSolarNightMin = 6 * 60;
template <typename At>
std::optional<int> solarIn(At at, size_t count, const DaySpan& day) {
    if (!day.known()) return std::nullopt;
    size_t i = 0;
    Sample s;
    // Back to midnight, then to the last reading of the night before it.
    while (i < count && at(i, s) && s.upMin >= day.from) i++;
    SolarDay sum;
    for (size_t b = i; b < count && at(b, s) && day.from - s.upMin < kSolarNightMin; b++)
        if (s.solarYieldDaWh != kUnknown) {
            sum.before(s.upMin, s.solarYieldDaWh);
            break;
        }
    while (i-- > 0)
        if (at(i, s) && day.has(s.upMin) && s.solarYieldDaWh != kUnknown) sum.during(s.upMin, s.solarYieldDaWh);
    return sum.wh();
}

/// Energy used in a day, and the minutes it was measured for: never made up for the rest.
struct Used {
    int wh = 0, minutes = 0;
};
template <typename At>
Used usedIn(At at, size_t count, const DaySpan& day) {
    int32_t wattMinutes = 0;
    Used u;
    Sample s;
    for (size_t i = 0; i < count && at(i, s) && s.upMin >= day.from; i++)  // newest first
        if (const auto w = usedW(s); w && day.has(s.upMin)) wattMinutes += *w, u.minutes++;
    u.wh = int((wattMinutes + (wattMinutes < 0 ? -30 : 30)) / 60);
    return u;
}

/// The graphs, and today's figures.
struct Day {
    Series battery, inside, solar, fridge, air, fan;  // %, heater's unit, W, °F × 10, CO2 ppm, speed × 10
    std::optional<int> solarWh;                       // collected today
    Used used;                                        // today
    DaySpan today;
    SolarToday solarToday;
    void endsAt(int64_t t) {
        for (Series* s : {&battery, &inside, &solar, &fridge, &air, &fan}) s->endsAt = t;
    }
};
/// `today` unknown: the graphs alone.
template <typename At>
Day dayOf(At at, size_t count, int32_t nowUpMin, const DaySpan& today) {
    return {daySeries(at, count, nowUpMin, today, &Sample::batterySoc),
            daySeries(at, count, nowUpMin, today, &Sample::heaterRoom),
            daySeries(at, count, nowUpMin, today, &Sample::solarW),
            daySeries(at, count, nowUpMin, today, &Sample::fridgeDeciF),
            daySeries(at, count, nowUpMin, today, &Sample::co2Ppm),
            daySeries(at, count, nowUpMin, today, &Sample::fanSpeed, 48, 10),
            solarIn(at, count, today),
            usedIn(at, count, today),
            today,
            solarToday(at, count, today)};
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
