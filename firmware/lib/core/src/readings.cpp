#include "readings.h"

#include <algorithm>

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

Millis freshFor(Device d, bool watching) {
    switch (d) {
        // Read every 5 s while watching, visited every 5 min idle.
        case Device::battery:
        case Device::heater: return watching ? 15 * kSecond : 11 * kMinute;
        // The dish: every 5 s while watching, every minute idle.
        case Device::dish: return watching ? 15 * kSecond : 2 * kMinute + 10 * kSecond;
        // Broadcasts: the Victron every second or so; the Mopeka and Shelly about once a minute.
        case Device::solar: return kMinute;
        case Device::propane:
        case Device::fridge: return 150 * kSecond;
        // The hub's own sensors: every 5 s and every second.
        case Device::air: return 15 * kSecond;
        case Device::tilt: return 5 * kSecond;
    }
    return kMinute;
}

bool fresh(Device d, Millis at, Millis now, bool watching) {
    return at && now >= at && now - at <= freshFor(d, watching);
}

}  // namespace hub::readings
