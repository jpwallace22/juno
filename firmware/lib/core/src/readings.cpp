#include "readings.h"
#include "graph_touch.h"
#include "run_out.h"
#include "van_state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hub::readings {

const char* levelName(Level l) {
    switch (l) {
        case Level::good: return "good";
        case Level::low: return "low";
        case Level::critical: return "critical";
    }
    return "good";
}

Level batteryLevel(int soc) {
    if (soc >= kBatteryGoodPct) return Level::good;
    if (soc >= kBatteryCriticalPct) return Level::low;
    return Level::critical;
}

Level airLevel(int ppm) {
    if (ppm < kAirStuffyPpm) return Level::good;
    if (ppm < kAirBadPpm) return Level::low;
    return Level::critical;
}

Level propaneLevel(int pct) {
    if (pct > kPropaneGoodPct) return Level::good;
    if (pct > kPropaneCriticalPct) return Level::low;
    return Level::critical;
}

BatteryEta batteryEta(const juno::redodo::Reading& r) {
    BatteryEta e;
    if (r.amps > kBatterySteadyAmps) {
        if (r.socPercent >= 100) return e.kind = BatteryEta::Kind::full, e;
        e.kind = BatteryEta::Kind::toFull;
        e.hours = std::max(double(r.capacityAh) - r.remainingAh, 0.0) / r.amps;
        return e;
    }
    if (r.amps < -kBatterySteadyAmps) {
        e.kind = BatteryEta::Kind::toEmpty;
        e.hours = std::min(r.remainingAh, double(r.capacityAh)) / -r.amps;
        return e;
    }
    e.kind = r.socPercent >= 100 ? BatteryEta::Kind::full : BatteryEta::Kind::steady;
    return e;
}

std::optional<RunsOut> runsOut(const RunOut& r, int64_t now, int64_t forecastGot) {
    if (r.kind == RunOut::Kind::unknown) return {};
    RunsOut o;
    o.to = r.to;
    if (now - forecastGot >= kForecastOldS) o.forecastAgeS = now - forecastGot;
    if (r.kind == RunOut::Kind::never) return o.never = true, o;
    o.at = r.at;
    const int64_t left = r.at - now;
    o.level = left <= kRunOutCriticalHours * 3600 ? Level::critical
              : left <= kRunOutLowHours * 3600    ? Level::low
                                                  : Level::good;
    using graph::timeText;
    o.text = left < kRunOutDateHours * 3600 ? timeText("%a ", r.at) + timeText("%I %p", r.at)
                                            : timeText("%b ", r.at) + timeText("%d", r.at);
    return o;
}

const char* etaName(BatteryEta::Kind k) {
    switch (k) {
        case BatteryEta::Kind::full: return "full";
        case BatteryEta::Kind::steady: return "steady";
        case BatteryEta::Kind::toFull: return "toFull";
        case BatteryEta::Kind::toEmpty: return "toEmpty";
    }
    return "steady";
}

FridgeState fridgeState(double f) {
    if (f > kFridgeWarmF) return FridgeState::warm;
    if (f < kFridgeFreezingF) return FridgeState::freezing;
    return FridgeState::cold;
}

const char* fridgeName(FridgeState s) {
    switch (s) {
        case FridgeState::cold: return "cold";
        case FridgeState::warm: return "warm";
        case FridgeState::freezing: return "freezing";
    }
    return "cold";
}

Millis freshFor(Device d) {
    switch (d) {
        // Visited every 5 min idle. The same while watching (read every 5 s): someone just opening Juno sees the
        // last visit's reading, which is on time (decided 2026-12-25).
        case Device::battery:
        case Device::heater: return 5 * kMinute;
        // The dish: every minute idle. The same while watching (every 5 s): waking the hub's screen shows the last
        // minute's reading, which is on time. If it stops answering, the hub says so itself (dish.cpp, lose).
        case Device::dish: return 2 * kMinute + 10 * kSecond;
        // Broadcasts: the Victron and the fan's board every second or so; the Mopeka and Shelly about once a minute.
        case Device::solar:
        case Device::fan: return kMinute;
        case Device::propane:
        case Device::fridge: return 150 * kSecond;
        // The hub's own sensors: every 5 s and every second.
        case Device::air: return 15 * kSecond;
        case Device::tilt: return 5 * kSecond;
        // Starlink's count of the data used: every 15 min while Space Beam is online (usage.h).
        case Device::usage: return 35 * kMinute;
    }
    return kMinute;
}

bool fresh(Device d, Millis at, Millis now) { return at && now >= at && now - at <= freshFor(d); }

// ---- Warnings

std::string batteryWarning(const juno::redodo::Reading& r) {
    if (!r.faultFlags) return "";
    char buf[32];
    snprintf(buf, sizeof buf, "BMS fault 0x%08X", unsigned(r.faultFlags));
    return buf;
}

/// Common charger error codes (Victron MPPT error list).
static const char* chargerErrorName(int e) {
    switch (e) {
        case 2: return "Battery voltage too high";
        case 17: return "Charger too hot";
        case 18: return "Charger over-current";
        case 20: return "Bulk time limit reached";
        case 26: return "Terminals overheated";
        case 33: return "Solar voltage too high";
        case 34: return "Solar current too high";
        case 38: return "Input shutdown (battery over-voltage)";
        case 39: return "Input shutdown";
        default: return nullptr;
    }
}

std::string solarWarning(const juno::victron::Solar& s) {
    if (!s.error || !*s.error) return "";
    const char* name = chargerErrorName(*s.error);
    return "Charger error " + std::to_string(*s.error) + (name ? std::string(": ") + name : "");
}

std::string heaterWarning(const juno::velit::Status& h) {
    if (!h.fault) return "";
    const char* name = juno::velit::faultName(h.fault);
    return "Fault " + std::to_string(h.fault) + (name ? std::string(": ") + name : "");
}

std::string dishWarning(const juno::starlink::Summary& s) { return s.alert; }

}  // namespace hub::readings

namespace hub {

bool plausible(const Tilt& t) {
    const double g = std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z);
    return g > 0.8 && g < 1.2;
}

Lean leanFrom(const Tilt& level, const Tilt& now) {
    // Each axis's angle in its own vertical plane (against the down axis, Y), minus the level's.
    constexpr double kDeg = 180 / 3.14159265358979323846;
    auto along = [&](double a, double y) { return std::atan2(a, -y) * kDeg; };
    return {along(now.x, now.y) - along(level.x, level.y), along(now.z, now.y) - along(level.z, level.y)};
}

}  // namespace hub
