#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "sample.h"

/// What the van uses (docs/HUB.md, "When the battery runs out"): Space Beam and the fan by their own watts, and the rest as whichever
/// of four patterns has fitted the last hours best. Hours are Unix time ÷ 3600. Saved as it lies here.
namespace hub {

/// One minute of the history, taken apart.
struct MinuteUse {
    bool ok = false;
    float total = 0, beam = 0, fan = 0,
          rest = 0;  // W. The total and the rest can be below 0: they even out over an hour
    bool beamOn = false, beamKnown = false, fanOn = false;
    int speed = 0;
};
MinuteUse useIn(const Sample& s, float fanFactor);

/// An hour of it: averages over its good minutes.
struct HourSeen {
    static constexpr int kGood = 50;  // minutes: fewer, and the hour doesn't count
    int good = 0, beamOn = 0, beamKnown = 0, fanOn = 0;
    float total = 0, beam = 0, fan = 0, rest = 0, solar = 0;  // W, over the whole hour
    std::array<float, 11> fanW{};                             // summed at each speed
    std::array<int, 11> fanMin{};
    bool bulk = false;  // the battery took all the panels gave, throughout
    bool counts() const { return good >= kGood; }
};

/// How it is at one moment: what's on, and the middle of the last 3 hours' rest.
struct UseNow {
    static constexpr int kMinutes = 180, kEnough = 30;
    bool known = false;
    bool beamOn = false, fanOn = false;
    float beam = 0, fan = 0;  // W, as reported; 0 if it doesn't say
    int speed = 0;
    std::optional<float> rest;
    bool switchedFrom(const UseNow& o) const { return beamOn != o.beamOn || fanOn != o.fanOn || speed != o.speed; }
};

struct UseModel {
    enum Pattern { yesterday, livedIn, empty, asNow, kPatterns };
    static constexpr int kHours = 48;
    static constexpr float kSlowest = 0.1f;  // as PanelModel's
    static constexpr float kMissW = 10;      // a pattern this much further off counts e times less
    static constexpr float kHalfLifeH = 6;   // how fast an old miss is forgotten
    static constexpr float kLivedW = 20;     // this much more than standing empty is mostly living

    uint32_t lastHour = 0;                                        // the newest one learned from
    int16_t restDeciW[kHours];                                    // by hour % 48
    float miss[kPatterns] = {-1, -1, -1, -1};                     // W, running; below 0: never scored
    float lived[24] = {}, beamShare[24] = {}, fanShare[24] = {};  // by hour of day, from lived-in hours only
    float livedHours[24] = {};
    float stood[24] = {}, stoodHours[24] = {};  // the same, from hours when it stood empty
    float beamW = 0, beamHours = 0;             // while on
    float fanW[11] = {}, fanHours[11] = {};     // at each speed
    float beamFor = 0, fanFor = 0;              // hours on so far
    float beamStretch = 0, fanStretch = 0;      // how long it's usually left on; 0: never seen it end
    float fanFactor = 1;                        // what the battery sees of a watt the fan's board reports

    UseModel() { std::fill(std::begin(restDeciW), std::end(restDeciW), kUnknown); }

    /// The hour just gone. `before`: how it was at its start.
    void learn(uint32_t hour, int hourOfDay, const HourSeen& seen, const UseNow& before);
    /// The fan's speed changed: the total's jump against the fan's own.
    void fanJump(float totalJump, float fanJump);
    bool sound() const;

    std::optional<float> quietest()
        const;  // W: the lowest 3 hours in a row. What living is told apart by, not a forecast
    std::optional<float> standing(int hourOfDay) const;
    std::optional<float> dayAgo(uint32_t hour) const;
    float livingNow() const;  // 0 standing empty, to 1

    /// What's expected, hour by hour, as things are now.
    class Ahead {
    public:
        Ahead(const UseModel& m, const UseNow& now);
        struct Watts {
            float beam = 0, fan = 0, rest = 0;
            float all() const { return beam + fan + rest; }
        };
        bool known() const { return known_; }
        Watts at(int hoursAhead, uint32_t hour, int hourOfDay) const;
        const std::array<float, kPatterns>& weights() const { return weight_; }

    private:
        std::optional<float> pattern(int p, int hoursAhead, uint32_t hour, int hourOfDay) const;
        const UseModel& m_;
        UseNow now_;
        std::optional<float> empty_;
        float living_ = 0;
        std::array<float, kPatterns> weight_{};
        bool known_ = false;
    };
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
HourSeen seenHour(At at, size_t count, int32_t fromMin, float fanFactor) {
    HourSeen h;
    int bulk = 0;
    Sample s;
    for (size_t i = backTo(at, count, fromMin + 59); i < count && at(i, s) && s.upMin >= fromMin; i++) {
        const MinuteUse u = useIn(s, fanFactor);
        if (!u.ok) continue;
        h.good++, h.total += u.total, h.beam += u.beam, h.fan += u.fan, h.rest += u.rest, h.solar += s.solarW;
        h.beamOn += u.beamOn, h.beamKnown += u.beamKnown, h.fanOn += u.fanOn;
        if (u.fanOn && s.fanDeciW != kUnknown) h.fanW[size_t(u.speed)] += u.fan, h.fanMin[size_t(u.speed)]++;
        // 3 is bulk. Before the history kept the charger's state: it was never held back at 98 % or less.
        bulk += s.chargerState == 3 || (s.chargerState == 0xFF && s.batterySoc != kUnknown && s.batterySoc <= 98);
    }
    if (!h.good) return h;
    for (float* v : {&h.total, &h.beam, &h.fan, &h.rest, &h.solar}) *v /= float(h.good);
    h.rest = std::max(h.rest, 0.0f), h.total = h.beam + h.fan + h.rest;  // never less than what says it's running
    h.bulk = bulk == h.good;
    return h;
}

/// `newest`: the minute it is about.
template <typename At>
UseNow useAt(At at, size_t count, int32_t newest, float fanFactor) {
    UseNow n;
    std::array<int16_t, UseNow::kMinutes> rest;
    size_t got = 0;
    Sample s;
    for (size_t i = backTo(at, count, newest); i < count && at(i, s) && newest - s.upMin < UseNow::kMinutes; i++) {
        const MinuteUse u = useIn(s, fanFactor);
        if (!n.known && newest - s.upMin < 3) {
            n.known = true;
            n.beamOn = u.beamOn, n.fanOn = u.fanOn, n.beam = u.beam, n.fan = u.fan, n.speed = u.speed;
        }
        if (u.ok) rest[got++] = int16_t(std::clamp(u.rest * 10, -32000.0f, 32000.0f));
    }
    if (got >= size_t(UseNow::kEnough)) {
        std::nth_element(rest.begin(), rest.begin() + got / 2, rest.begin() + got);
        n.rest = std::max(rest[got / 2] / 10.0f, 0.0f);
    }
    return n;
}

/// The fan's speed changing within an hour, with 5 steady minutes on each side: teaches what its watts are worth.
template <typename At>
void learnFanJumps(At at, size_t count, int32_t fromMin, UseModel& m) {
    constexpr int kSide = 5;
    std::array<MinuteUse, 60 + 2 * kSide> u;  // by minute, from 5 before the hour
    Sample s;
    const int32_t first = fromMin - kSide;
    for (size_t i = backTo(at, count, first + int32_t(u.size()) - 1); i < count && at(i, s) && s.upMin >= first; i++)
        u[size_t(s.upMin - first)] = useIn(s, 1);
    for (size_t c = kSide; c < kSide + 60; c++) {
        if (!u[c].ok || !u[c - 1].ok || u[c].speed == u[c - 1].speed) continue;
        float total = 0, fan = 0;
        bool steady = true;
        // The minute it changed in is neither one nor the other.
        for (size_t k = 1; k < size_t(kSide) && steady; k++) {
            const MinuteUse &a = u[c + k], &b = u[c - k];
            steady = a.ok && b.ok && a.speed == u[c].speed && b.speed == u[c - 1].speed && a.beamOn == b.beamOn;
            total += (a.total - b.total) / (kSide - 1), fan += (a.fan - b.fan) / (kSide - 1);
        }
        if (steady) m.fanJump(total, fan);
    }
}

}  // namespace hub
