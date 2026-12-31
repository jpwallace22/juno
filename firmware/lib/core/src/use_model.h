#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>

#include "sample.h"

/// What the van uses (docs/HUB.md, "When the battery runs out"): a rolling average of the total, by the hour. Hours are Unix
/// time ÷ 3600. Saved as it lies here.
namespace hub {

/// An hour of the history: averages over its good minutes.
struct HourSeen {
    static constexpr int kGood = 50;  // minutes: fewer, and the hour doesn't count
    int good = 0;
    float total = 0, solar = 0;  // W
    bool bulk = false;           // the battery took all the panels gave, throughout
    bool counts() const { return good >= kGood; }
};

struct UseModel {
    static constexpr float kNewest = 0.30f;   // how much the newest day counts in the usual
    static constexpr float kCarriedH = 48;    // how long the last day's difference is carried forward, fading
    static constexpr int kCatchUpH = 7 * 24;  // hours to learn from when starting anew: all the history holds

    uint32_t lastHour = 0;  // the newest one learned from
    float usual[24] = {};   // W, by hour of day
    float days[24] = {};    // seen
    float last[24];         // W, the last 24 hours, by hour of day; below 0: not seen

    UseModel() { std::fill(last, last + 24, -1.0f); }

    /// The hour just gone. One that doesn't count is passed over.
    void learn(uint32_t hour, int hourOfDay, const HourSeen& seen);
    /// W expected in an hour of the day, that many hours from now.
    float at(int hoursAhead, int hourOfDay) const;
    /// W: the last 24 hours against the usual. All 24, so each hour of the day counts once: a quiet night isn't taken for leaving.
    float lately() const;
    bool known() const;  // a day's worth of hours has been seen
    bool sound() const;
};

/// Where in the history a minute is. `at(i, out)` reads the i-th newest; the answer is the newest one no later than `upMin`.
template <typename At>
size_t backTo(At at, size_t count, int32_t upMin) {
    size_t lo = 0, hi = count;
    Sample s;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (at(mid, s) && s.upMin > upMin) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

template <typename At>
HourSeen seenHour(At at, size_t count, int32_t fromMin) {
    HourSeen h;
    int bulk = 0;
    Sample s;
    for (size_t i = backTo(at, count, fromMin + 59); i < count && at(i, s) && s.upMin >= fromMin; i++) {
        const auto used = usedW(s);
        if (!used) continue;
        h.good++, h.total += float(*used), h.solar += s.solarW;
        // 3 is bulk. Before the history kept the charger's state: it was never held back at 98 % or less.
        bulk += s.chargerState == 3 || (s.chargerState == 0xFF && s.batterySoc != kUnknown && s.batterySoc <= 98);
    }
    if (!h.good) return h;
    // The battery and the charger are read a moment apart: a minute can be off either way, even below 0. The hour evens it out.
    h.total = std::max(h.total / float(h.good), 0.0f), h.solar /= float(h.good);
    h.bulk = bulk == h.good;
    return h;
}

}  // namespace hub
