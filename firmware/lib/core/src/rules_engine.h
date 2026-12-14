#pragma once
#include <cstdint>
#include <functional>
#include <optional>

#include "core_time.h"
#include "dashboard.h"
#include "readings.h"
#include "van_state.h"

/// Alert rules (docs/HUB.md §5.6). Each fires on an edge; rules only inform, never act on a device.
namespace hub {

enum class Level : uint8_t { info, warning, urgent };

struct Event {
    uint32_t id;
    uint32_t upS;  // seconds since boot when it happened
    Level level;
    char rule[16];
    char text[96];
};

constexpr size_t kEventCapacity = 2000;

struct RulesConfig {
    int batteryLowSoc = 25, batteryLowClearSoc = 30;
    Millis batteryLowFor = 5 * kMinute;
    double fridgeWarmF = readings::kFridgeWarmF, fridgeWarmClearF = 38;  // the line every screen uses
    Millis fridgeWarmFor = 30 * kMinute;
    double propaneLowPct = 15;
    Millis propaneRepeat = kDay;
    Millis silentAfter = 30 * kMinute;
};

class RulesEngine {
public:
    using Sink = std::function<void(const Event&)>;

    explicit RulesEngine(RulesConfig config = {}) : cfg_(config) {}
    void setSink(Sink sink) { sink_ = std::move(sink); }

    void restarted(const char* reason, Millis now);
    void evaluate(const VanState& v, Millis now);
    /// The tank, from the hub's settings (its full mark): the same model as every screen.
    void setPropaneTank(const PropaneTank& t) { tank_ = t; }

private:
    /// "Held for a while" with a separate clear condition (hysteresis).
    struct Sustained {
        Millis since = 0;
        bool sinceSet = false, active = false;
        bool update(bool on, bool clear, Millis forMs, Millis now);
    };
    struct Silent {
        const char* name;
        const char* rule;
        bool active = false;
    };

    void emit(Level level, const char* rule, Millis now, const char* fmt, ...);
    void silent(Silent& s, Millis at, Millis now);

    RulesConfig cfg_;
    Sink sink_;
    uint32_t nextID_ = 1;
    PropaneTank tank_;
    std::optional<juno::velit::Status> lastHeater_;
    Sustained batteryLow_, fridgeWarm_;
    std::optional<Millis> propaneLowAt_;
    Silent silentBattery_{"Battery", "silent-battery"}, silentSolar_{"Solar charger", "silent-solar"},
        silentHeater_{"Heater", "silent-heater"}, silentPropane_{"Propane sensor", "silent-propane"},
        silentFridge_{"Fridge sensor", "silent-fridge"};
};

}  // namespace hub
