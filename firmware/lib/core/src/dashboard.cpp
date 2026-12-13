#include "dashboard.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <algorithm>

namespace hub {

namespace {
using namespace juno;

std::string fmt(const char* f, ...) {
    char buf[96];
    va_list args;
    va_start(args, f);
    vsnprintf(buf, sizeof buf, f, args);
    va_end(args);
    return buf;
}

Cell never() { return {"-", "not heard yet", Tone::dim}; }

/// Fills in a cell for a reading taken at `at`: the value and tone as given while fresh; greyed
/// with its age (in place of the detail) once stale.
Cell cell(std::string value, std::string detail, Tone tone, Millis at, Millis now) {
    const int64_t age = ageS(at, now);
    if (age < 0) return never();
    if (age <= kDashboardStaleS) return {std::move(value), std::move(detail), tone};
    const std::string ago = age < 2 * 3600 ? fmt("%lld min ago", (long long)(age / 60))
                                           : fmt("%lld h ago", (long long)(age / 3600));
    return {std::move(value), ago, Tone::dim};
}
}  // namespace

const char* airWord(int ppm) {
    if (ppm < 800) return "Fresh";
    if (ppm < 1000) return "Good";
    if (ppm < 1400) return "Stuffy";
    if (ppm < 2000) return "Poor";
    return "Bad";
}

HeaterPage makeHeaterPage(const VanState& v, Millis now) {
    HeaterPage p;
    if (v.heaterSensors && v.heaterSensors->roomTemp)
        p.inside = cell(fmt("%d°", *v.heaterSensors->roomTemp), "", Tone::normal, v.heaterAt, now);
    else
        p.inside = never();
    if (!v.heater) return p.state = "-", p;
    const auto& h = *v.heater;
    p.known = true;
    p.state = h.fault ? fmt("fault %d", h.fault) : velit::stateName(h.machineState);
    if (v.heaterSensors && v.heaterSensors->supplyVolts) p.supply = fmt("%.1f V", *v.heaterSensors->supplyVolts);
    p.on = h.isOn();
    p.coolingDown = h.machineState == 2;
    p.thermostat = h.thermostatMode;
    p.fahrenheit = h.fahrenheit;
    p.setTemp = h.setTemp;
    p.gear = h.gear;
    return p;
}

double PropaneTank::fraction(double mm) const {
    return fullMM > emptyMM ? std::max(0.0, std::min(1.0, (mm - emptyMM) / (fullMM - emptyMM))) : 0;
}

Dashboard makeDashboard(const VanState& v, Millis now, const PropaneTank& tank) {
    Dashboard d;

    if (v.battery) {
        const auto& b = *v.battery;
        const Tone tone = b.socPercent >= 50 ? Tone::good : b.socPercent >= 20 ? Tone::warn : Tone::bad;
        const std::string state = b.amps < -0.2  ? fmt("%.0f h left", b.remainingAh / -b.amps)
                                  : b.amps > 0.2 ? "charging"
                                                 : "resting";
        d.battery = cell(fmt("%d%%", b.socPercent), state, tone, v.batteryAt, now);
        d.batteryVA = fmt("%.2f V   %+.1f A", b.volts, b.amps);
    } else {
        d.battery = never();
    }

    if (v.heaterSensors && v.heaterSensors->roomTemp) {
        d.inside = cell(fmt("%d°", *v.heaterSensors->roomTemp), "", Tone::normal, v.heaterAt, now);
    } else {
        d.inside = never();
    }

    if (v.solar && v.solar->pvW) {
        const auto& s = *v.solar;
        d.solar = cell(fmt("%d W", *s.pvW),
                       fmt("%s   %.1f kWh today", s.chargeState ? victron::chargeStateName(*s.chargeState) : "-",
                           s.yieldWh.value_or(0) / 1000.0),
                       Tone::normal, v.solarAt, now);
    } else {
        d.solar = never();
    }

    if (v.heater) {
        const auto& h = *v.heater;
        const std::string detail = h.fault ? fmt("fault %d", h.fault)
                                   : h.thermostatMode
                                       ? fmt("%s   set %d°", velit::stateName(h.machineState), h.setTemp)
                                       : fmt("%s   gear %d", velit::stateName(h.machineState), h.gear);
        d.heater = cell(h.isOn() ? "On" : "Off", detail, h.fault ? Tone::bad : h.isOn() ? Tone::warn : Tone::normal,
                        v.heaterAt, now);
    } else {
        d.heater = never();
    }

    if (v.fridge && v.fridge->temperatureC) {
        const double f = *v.fridge->temperatureC * 9 / 5 + 32;
        d.fridge = cell(fmt("%.1f°F", f), fmt("%.0f%% RH", v.fridge->humidityPercent.value_or(NAN)),
                        f > 41 ? Tone::warn : Tone::normal, v.fridgeAt, now);
    } else {
        d.fridge = never();
    }

    if (v.propaneTrustedMM) {
        const double full = tank.fraction(*v.propaneTrustedMM);
        const int pct = int(std::lround(full * 100));
        d.propane = cell(fmt("%d%%", pct), fmt("%.1f lb left", full * tank.capacityLb),
                         pct < 10 ? Tone::bad : pct < 25 ? Tone::warn : Tone::normal, v.propaneTrustedAt, now);
    } else {
        d.propane = never();
    }

    if (v.dish) {
        const auto& s = *v.dish;
        d.starlink = cell(s.latencyMs ? fmt("%.0f ms", *s.latencyMs) : starlink::stateName(s.state),
                          fmt("%s   %.0f W", starlink::stateName(s.state), s.powerNowW.value_or(NAN)),
                          s.state == starlink::State::online ? Tone::normal : Tone::warn, v.dishAt, now);
    } else {
        d.starlink = {"Off", "not reachable", Tone::dim};
    }

    if (v.air) {
        const int ppm = v.air->co2Ppm;
        d.air = cell(airWord(ppm), fmt("%d ppm", ppm),
                     ppm >= 2000 ? Tone::bad : ppm >= 1000 ? Tone::warn : Tone::normal, v.airAt, now);
    } else {
        d.air = never();
    }

    return d;
}

}  // namespace hub
