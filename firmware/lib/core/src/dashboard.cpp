#include "dashboard.h"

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

/// "low 64°, high 81°" from a day series (`tenths`: the series is in tenths).
std::string lowHigh(const Series& s, bool tenths = false, const char* between = ", ") {
    if (!s.known()) return "";
    const double k = tenths ? 10.0 : 1.0;
    return fmt("low %.0f°%shigh %.0f°", s.lo / k, between, s.hi / k);
}

StateCard stateCard(DeviceState s, const Cell& c) { return {std::move(s), c.heard, c.stale, c.age}; }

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

std::string etaText(const readings::BatteryEta& e) {
    using K = readings::BatteryEta::Kind;
    if (e.kind == K::full) return "Full";
    if (e.kind == K::steady) return "Steady";
    const std::string time = e.hours < 1    ? fmt("%.0f min", std::max(1.0, e.hours * 60))
                             : e.hours < 48 ? fmt("%.0f h", e.hours)
                                            : fmt("%.0f days", e.hours / 24);
    return time + (e.kind == K::toFull ? " to full" : " left");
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
    if (!v.heater) return p;
    const auto& h = *v.heater;
    p.known = true;
    p.status = h;
    p.warning = readings::heaterWarning(h);
    if (v.heaterSensors && v.heaterSensors->supplyVolts) p.supply = fmt("%.1f V", *v.heaterSensors->supplyVolts);
    p.on = h.isOn();
    p.coolingDown = h.machineState == 2;
    p.thermostat = h.thermostatMode;
    p.fahrenheit = h.fahrenheit;
    p.setTemp = h.setTemp;
    p.lowest = h.lowest(), p.highest = h.highest();
    p.gear = h.gear;
    return p;
}

std::string limitText(const usage::Month& m) { return m.limitGB > 0 ? fmt("/ %.0f GB", m.limitGB) : "GB"; }

StateCard spaceBeam(const VanState& v, Millis now, bool watching) {
    const std::string problem = v.dish ? readings::dishWarning(*v.dish) : "";
    StateCard c = stateCard(spaceBeamState(v.dish, v.dishLost, problem), cell(Device::dish, v.dishAt, now, watching));
    if (v.dishLost) c.heard = true, c.stale = false;  // the hub knows it now
    return c;
}

double PropaneTank::fraction(double mm) const {
    return fullMM > emptyMM ? std::max(0.0, std::min(1.0, (mm - emptyMM) / (fullMM - emptyMM))) : 0;
}

Dashboard makeDashboard(const VanState& v, Millis now, const PropaneTank& tank, bool watching, const Day& day) {
    Dashboard d;
    d.day = day;

    if (v.battery) {
        const auto& b = *v.battery;
        Cell& c = d.battery = cell(Device::battery, v.batteryAt, now, watching);
        c.value = fmt("%d", b.socPercent), c.unit = "%";
        c.tone = levelTone(readings::batteryLevel(b.socPercent));
        c.meter = std::max(0, std::min(100, b.socPercent));
        const std::string amps = fmt("%.1f A", std::fabs(b.amps));
        c.left = fmt("%.2f V    ", b.volts) + (amps == "0.0 A" ? "" : b.amps > 0 ? "+" : "−") + amps;
        c.right = etaText(readings::batteryEta(b));
        c.warning = readings::batteryWarning(b);
        if (day.battery.known()) c.range = fmt("%d%% to %d%%", int(day.battery.lo), int(day.battery.hi));
    } else {
        d.battery = never();
    }

    if (v.heaterSensors && v.heaterSensors->roomTemp) {
        Cell& c = d.inside = cell(Device::heater, v.heaterAt, now, watching);
        c.value = fmt("%d°", *v.heaterSensors->roomTemp);
        c.left = lowHigh(day.inside);
        if (day.inside.known())
            c.right = "24 h", c.range = fmt("high %d°\nlow %d°", int(day.inside.hi), int(day.inside.lo));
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

    if (v.heater)
        d.heater = stateCard(heaterState(*v.heater, std::nullopt, readings::heaterWarning(*v.heater)),
                             cell(Device::heater, v.heaterAt, now, watching));

    if (v.fridge && v.fridge->temperatureC) {
        const double f = *v.fridge->temperatureC * 9 / 5 + 32;
        Cell& c = d.fridge = cell(Device::fridge, v.fridgeAt, now, watching);
        c.value = fmt("%.1f°", f);
        const auto st = readings::fridgeState(f);
        c.tone = st == readings::FridgeState::warm       ? Tone::bad
                 : st == readings::FridgeState::freezing ? Tone::warn
                                                         : Tone::normal;
        c.left = lowHigh(day.fridge, true, "  ");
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

    SpaceBeamCard& beam = d.spaceBeam;
    static_cast<StateCard&>(beam) = spaceBeam(v, now, watching);
    const DeviceState& s = beam.state;
    if (v.dish && s.look != DeviceState::Look::off && !s.fault) {
        // Latency, then how long the dish has been on (wide gap: two readings, one line).
        beam.left = s.line;
        if (v.dish->dishUptimeS > 0) beam.left += (beam.left.empty() ? "" : "    ") + onFor(v.dish->dishUptimeS);
        if (v.dish->powerNowW) beam.right = fmt("%.0f W", *v.dish->powerNowW);
    }
    beam.state.line.clear();
    if (v.usage) {
        // "Obstructed" leaves no room beside it: the figure then goes under it.
        if (s.look == DeviceState::Look::waiting) beam.right = fmt("%.1f GB", v.usage->gb);
        else beam.used = fmt("%.1f", v.usage->gb), beam.limit = limitText(*v.usage);
    }

    if (v.air) {
        const int ppm = v.air->co2Ppm;
        Cell& c = d.air = cell(Device::air, v.airAt, now, watching);
        c.value = airWord(ppm);
        const readings::Level l = readings::airLevel(ppm);
        c.tone = l == readings::Level::critical ? Tone::bad : l == readings::Level::low ? Tone::warn : Tone::normal;
        c.left = fmt("%d ppm", ppm);
        c.right =
            c.stale ? c.age + " ago" : fmt("%.0f%% humidity", v.air->humidityPercent);  // its own age: another sensor
    } else {
        d.air = never();
    }

    if (v.fan && v.fan->known) d.fan = stateCard(fanState(*v.fan), cell(Device::fan, v.fanAt, now, watching));

    return d;
}

}  // namespace hub
