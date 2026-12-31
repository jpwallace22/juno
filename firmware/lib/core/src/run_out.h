#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "forecast.h"
#include "panel_model.h"
#include "use_model.h"

/// When the battery runs out (docs/HUB.md, "When the battery runs out"): plays the coming hours forward, panels against use.
namespace hub {

struct RunOut {
    enum class Kind : uint8_t { unknown, never, at };
    Kind kind = Kind::unknown;
    int to = 10;     // %: what it counts down to
    int64_t at = 0;  // Unix seconds, for `at`
};

struct BatteryNow {
    float percent = 0, leftAh = 0, fullAh = 0;
};

constexpr float kBatteryVolts = 12.8f;  // rated: what turns Ah into Wh
constexpr int kEmptyPct = 10, kAboveEmptyPct = 12;
constexpr int kNeverNeedsHours = 5 * 24;  // of forecast left, to say it doesn't run out

/// Down to 10 %, or to 0 % once it's there, until it's over 12 % again. `before`: what it was.
int countsDownTo(float percent, int before);

struct Outlook {
    RunOut runOut;
    std::optional<float> percentThen;  // at `wanted`
};
/// `hourOfDay`: local, now. `today`: PanelsToday's factor, until midnight. `forecast` may be null.
Outlook lookAhead(const Forecast* forecast, const PanelModel& panels, float today, const UseModel::Ahead& use,
                  const BatteryNow& battery, int to, int64_t now, int hourOfDay, int64_t wanted = 0);

/// What's shown: a change of kind has to hold for 10 minutes, unless something was just switched.
class SteadyRunOut {
public:
    static constexpr int64_t kHoldS = 10 * 60;
    static constexpr int64_t kMovedS = 45 * 60;  // a time is to the hour, and moves only when it's this far off
    /// True if what's shown changed.
    bool feed(const RunOut& now, int64_t at, bool switched);
    const RunOut& shown() const { return shown_; }

private:
    RunOut shown_, coming_;
    int64_t since_ = 0;
    bool any_ = false;
};

/// All that's learned, as it's saved.
struct Learned {
    static constexpr uint32_t kVersion = 1;
    uint32_t version = kVersion;
    PanelModel panels;
    UseModel use;
    float expectedPct = -1;   // at `expectedAt`, said the evening before
    uint32_t expectedAt = 0;  // Unix seconds

    uint32_t firstMeasured = 0;  // the first hour the panels were measured in, as it happened; 0: none yet
    uint32_t pastSeen = 0;       // 1: the days before that have been looked at

    /// The history from before the first measured hour can measure the panels too, given its weather. The hour (Unix time ÷ 3600)
    /// it wants that from; 0: it has seen it, or holds nothing older. `oldest`: the history's first whole hour.
    uint32_t pastWantedFrom(uint32_t oldest, uint32_t hourNow) const;
    uint32_t pastEnds(uint32_t hourNow) const { return firstMeasured ? firstMeasured : hourNow; }

    /// Nothing if it's from another version, or damaged.
    static std::unique_ptr<Learned> load(const void* data, size_t n);
};

}  // namespace hub
