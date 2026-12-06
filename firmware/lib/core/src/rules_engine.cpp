#include "rules_engine.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hub {

bool RulesEngine::Sustained::update(bool on, bool clear, Millis forMs, Millis now) {
    if (active) {
        if (clear) active = false, sinceSet = false;
        return false;
    }
    if (!on) return sinceSet = false, false;
    if (!sinceSet) since = now, sinceSet = true;
    if (now - since >= forMs) return active = true;
    return false;
}

void RulesEngine::emit(Level level, const char* rule, Millis now, const char* fmt, ...) {
    Event e{};
    e.id = nextID_++;
    e.upS = uint32_t(now / kSecond);
    e.level = level;
    std::strncpy(e.rule, rule, sizeof e.rule - 1);
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(e.text, sizeof e.text, fmt, args);
    va_end(args);
    if (sink_) sink_(e);
}

void RulesEngine::restarted(const char* reason, Millis now) {
    // A restart the hub didn't choose (it froze, crashed or lost power briefly) is worth a look.
    const char* problems[] = {"crash", "task watchdog", "interrupt watchdog", "watchdog", "brownout"};
    Level level = Level::info;
    for (const char* p : problems)
        if (std::strcmp(reason, p) == 0) level = Level::warning;
    emit(level, "hub-restart", now, "Hub restarted (%s)", reason);
}

void RulesEngine::silent(Silent& s, Millis at, Millis now) {
    const bool isSilent = at && now >= at && now - at >= cfg_.silentAfter;  // only once heard at least once
    if (isSilent && !s.active) emit(Level::warning, s.rule, now, "%s silent for %d min", s.name,
                                    int(cfg_.silentAfter / kMinute));
    if (!isSilent && s.active) emit(Level::info, s.rule, now, "%s back", s.name);
    s.active = isSilent;
}

void RulesEngine::evaluate(const VanState& v, Millis now) {
    // Heater on/off and faults, on change only (not the first reading after boot).
    if (v.heater) {
        const auto& h = *v.heater;
        const char unit = h.fahrenheit ? 'F' : 'C';
        if (lastHeater_) {
            if (h.isOn() && !lastHeater_->isOn())
                emit(Level::info, "heater-on", now, "Heater on (%s, set %d°%c)",
                     h.thermostatMode ? "thermostat" : "manual", h.setTemp, unit);
            if (!h.isOn() && lastHeater_->isOn()) emit(Level::info, "heater-off", now, "Heater off");
            if (h.fault && h.fault != lastHeater_->fault) {
                const bool co = h.fault == 14;
                emit(co ? Level::urgent : Level::warning, "heater-fault", now, "Heater fault %d%s", h.fault,
                     co ? ": CO exceeded" : "");
            }
            if (!h.fault && lastHeater_->fault) emit(Level::info, "heater-fault", now, "Heater fault cleared");
        }
        lastHeater_ = h;
    }

    if (v.battery) {
        const int soc = v.battery->socPercent;
        if (batteryLow_.update(soc < cfg_.batteryLowSoc, soc >= cfg_.batteryLowClearSoc, cfg_.batteryLowFor, now))
            emit(Level::warning, "battery-low", now, "Battery low: %d %%", soc);
    }

    if (v.fridge && v.fridge->temperatureC) {
        const double f = *v.fridge->temperatureC * 9 / 5 + 32;
        if (fridgeWarm_.update(f > cfg_.fridgeWarmF, f < cfg_.fridgeWarmClearF, cfg_.fridgeWarmFor, now))
            emit(Level::warning, "fridge-warm", now, "Fridge warm: %.1f °F for %d min", f,
                 int(cfg_.fridgeWarmFor / kMinute));
    }

    if (v.propaneTrustedMM) {
        const double pct = std::max(
            0.0, std::min(100.0, (*v.propaneTrustedMM - cfg_.propaneEmptyMM) /
                                     (cfg_.propaneFullMM - cfg_.propaneEmptyMM) * 100));
        if (pct < cfg_.propaneLowPct && (!propaneLowAt_ || now - *propaneLowAt_ >= cfg_.propaneRepeat)) {
            propaneLowAt_ = now;
            emit(Level::warning, "propane-low", now, "Propane low: %.0f %%", pct);
        }
    }

    silent(silentBattery_, v.batteryAt, now);
    silent(silentSolar_, v.solarAt, now);
    silent(silentHeater_, v.heaterAt, now);
    silent(silentPropane_, v.propaneAt, now);
    silent(silentFridge_, v.fridgeAt, now);
}

}  // namespace hub
