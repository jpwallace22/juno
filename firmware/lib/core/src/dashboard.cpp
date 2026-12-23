#include "dashboard.h"

#include "fan_page.h"
#include "readings.h"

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

using readings::Device;

/// A card for a device never heard: a dash, greyed, no age.
Cell never(std::string value = "–") {
    Cell c;
    c.value = std::move(value);
    return c;
}

/// A card for a reading taken at `at`: stale once it missed its schedule (readings::fresh), and then
/// its age. On schedule there's no age: the filled dot says it's live.
Cell cell(Device dev, Millis at, Millis now, bool watching) {
    const int64_t age = ageS(at, now);
    if (age < 0) return never();
    Cell c;
    c.heard = true;
    c.stale = !readings::fresh(dev, at, now, watching);
    if (c.stale) c.age = ageText(age);
    return c;
}

/// "low 64°  high 81°" from a day series (`tenths`: the series is in tenths; `unit` after each number).
std::string lowHigh(const Series& s, bool tenths = false, const char* unit = "°") {
    if (!s.known()) return "";
    const double k = tenths ? 10.0 : 1.0;
    return fmt("low %.0f%s  high %.0f%s", s.lo / k, unit, s.hi / k, unit);
}

Tone levelTone(readings::Level l) {
    return l == readings::Level::good ? Tone::good : l == readings::Level::low ? Tone::warn : Tone::bad;
}
}  // namespace

std::string ageText(int64_t s) {
    return s < 3600    ? fmt("%lldm", (long long)std::max<int64_t>(1, s / 60))
           : s < 86400 ? fmt("%lldh", (long long)(s / 3600))
                       : fmt("%lldd", (long long)(s / 86400));
}

std::string onFor(double seconds) {
    const long m = long(std::max(0.0, seconds) / 60);
    if (m < 60) return fmt("%ldm", m);
    if (m < 24 * 60) return fmt("%ldh %ldm", m / 60, m % 60);
    return fmt("%ldd %ldh", m / (24 * 60), m / 60 % 24);
}

const char* airWord(int ppm) {
    if (ppm < 800) return "Fresh";
    if (ppm < 1000) return "Good";
    if (ppm < 1400) return "Stuffy";
    if (ppm < 2000) return "Poor";
    return "Bad";
}

HeaterPage makeHeaterPage(const VanState& v, Millis now, bool watching, const Day& day) {
    HeaterPage p;
    p.inside = makeDashboard(v, now, {}, watching, day).inside;
    p.insideDay = day.inside;
    if (!v.heater) return p.state = "–", p;
    const auto& h = *v.heater;
    p.known = true;
    p.state = h.fault ? fmt("Fault %d", h.fault) : velit::stateName(h.machineState);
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

Dashboard makeDashboard(const VanState& v, Millis now, const PropaneTank& tank, bool watching, const Day& day,
                        bool hasFan) {
    Dashboard d;
    d.hasFan = hasFan;
    d.day = day;

    if (v.battery) {
        const auto& b = *v.battery;
        const readings::BatteryEta e = readings::batteryEta(b);
        using K = readings::BatteryEta::Kind;
        Cell& c = d.battery = cell(Device::battery, v.batteryAt, now, watching);
        c.value = fmt("%d", b.socPercent), c.unit = "%";
        c.tone = levelTone(readings::batteryLevel(b.socPercent));
        c.meter = std::max(0, std::min(100, b.socPercent));
        c.left = fmt("%.2f V  %+.1f A", b.volts, b.amps);
        c.right = e.kind == K::toEmpty  ? fmt("%.0f h left", e.hours)
                  : e.kind == K::toFull ? fmt("Full in %.0f h", e.hours)
                  : e.kind == K::full   ? "Full"
                                        : "Steady";
        c.warning = readings::batteryWarning(b);
        c.subLeft = lowHigh(day.battery, false, "%");
        if (day.battery.known()) c.subRight = "24 h";
    } else {
        d.battery = never();
    }

    if (v.heaterSensors && v.heaterSensors->roomTemp) {
        Cell& c = d.inside = cell(Device::heater, v.heaterAt, now, watching);
        c.value = fmt("%d°", *v.heaterSensors->roomTemp);
        c.left = lowHigh(day.inside);
        if (day.inside.known()) c.right = "24 h";
    } else {
        d.inside = never();
    }

    if (v.solar && v.solar->pvW) {
        const auto& s = *v.solar;
        Cell& c = d.solar = cell(Device::solar, v.solarAt, now, watching);
        c.value = fmt("%d", *s.pvW), c.unit = "W";
        c.left = s.chargeState ? victron::chargeStateName(*s.chargeState) : "";
        const double wh = s.yieldWh.value_or(0);
        c.right = wh < 1000 ? fmt("%.0f Wh today", wh) : fmt("%.1f kWh today", wh / 1000);
        c.warning = readings::solarWarning(s);
    } else {
        d.solar = never();
    }

    if (v.heater) {
        const auto& h = *v.heater;
        Cell& c = d.heater = cell(Device::heater, v.heaterAt, now, watching);
        c.word = true;
        c.value = velit::stateName(h.machineState);
        c.tone = h.fault ? Tone::bad : Tone::normal;
        c.warning = readings::heaterWarning(h);  // the fault, on the warning line
        c.left = h.thermostatMode ? "Thermostat" : "Manual";
        c.right = h.thermostatMode ? fmt("set %d°", h.setTemp) : fmt("gear %d", h.gear);
    } else {
        d.heater = never();
    }

    if (v.fridge && v.fridge->temperatureC) {
        const double f = *v.fridge->temperatureC * 9 / 5 + 32;
        Cell& c = d.fridge = cell(Device::fridge, v.fridgeAt, now, watching);
        c.value = fmt("%.1f°", f);
        const auto st = readings::fridgeState(f);
        c.tone = st == readings::FridgeState::warm ? Tone::bad : st == readings::FridgeState::freezing ? Tone::warn : Tone::normal;
        c.left = lowHigh(day.fridge, true);
        if (day.fridge.known()) c.right = "24 h";
    } else {
        d.fridge = never();
    }

    if (v.propaneTrustedMM) {
        const double full = tank.fraction(*v.propaneTrustedMM);
        const int pct = int(std::lround(full * 100));
        Cell& c = d.propane = cell(Device::propane, v.propaneTrustedAt, now, watching);
        c.value = fmt("%d", pct), c.unit = "%";
        c.tone = levelTone(readings::propaneLevel(pct));
        c.meter = pct;
        c.right = fmt("%.1f lb", full * tank.capacityLb);
    } else {
        d.propane = never();
    }

    if (v.dish) {
        const auto& s = *v.dish;
        Cell& c = d.starlink = cell(Device::dish, v.dishAt, now, watching);
        c.word = true;
        c.value = starlink::stateName(s.state);
        c.tone = s.state == starlink::State::online ? Tone::normal : Tone::warn;
        // Latency, then how long the dish has been on (wide gap: two readings, one line).
        if (s.latencyMs) c.left = fmt("%.0f ms", *s.latencyMs);
        if (s.dishUptimeS > 0) c.left += (c.left.empty() ? "" : "    ") + onFor(s.dishUptimeS);
        if (s.powerNowW) c.right = fmt("%.0f W", *s.powerNowW);
        c.warning = readings::dishWarning(s);
    } else {
        d.starlink = never("Off");
        d.starlink.word = true;
    }

    if (v.air) {
        const int ppm = v.air->co2Ppm;
        Cell& c = d.air = cell(Device::air, v.airAt, now, watching);
        c.word = true;
        c.value = airWord(ppm);
        const readings::Level l = readings::airLevel(ppm);
        c.tone = l == readings::Level::critical ? Tone::bad : l == readings::Level::low ? Tone::warn : Tone::normal;
        c.left = fmt("%d ppm  %.0f%% RH", ppm, v.air->humidityPercent);
        if (day.air.known()) c.right = "24 h";
    } else {
        d.air = never();
    }

    if (hasFan) {
        if (v.fan) {
            const fan::View& f = *v.fan;
            const FanPage p = makeFanPage(f, v.fanAt, now);
            Cell& c = d.fan = cell(Device::fan, v.fanAt, now, watching);
            const bool automatic = f.mode == fan::Mode::automatic, manual = f.mode == fan::Mode::manual;
            c.value = p.hero, c.word = !automatic && !manual;
            c.unit = automatic ? "set" : manual ? "speed" : "";
            c.left = automatic ? "Auto  " + (f.running ? "Speed " + std::to_string(f.speed) : airText(f))
                     : manual  ? "Manual  " + (p.timerLeft.empty() ? airText(f) : p.timerLeft)
                               : p.heroWord;
            c.right = p.watts;
        } else {
            d.fan = never();
        }
        if (d.air.heard) {  // the air, as a line in Inside
            std::string word = d.air.value;
            word[0] = char(std::tolower(word[0]));
            d.inside.subWord = "Air " + word, d.inside.subTone = d.air.tone;
            d.inside.subLeft = fmt("%d ppm", v.air->co2Ppm), d.inside.subRight = fmt("%.0f%% RH", v.air->humidityPercent);
        }
    }

    return d;
}

}  // namespace hub
