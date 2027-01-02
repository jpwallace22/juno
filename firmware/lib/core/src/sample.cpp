#include "sample.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace hub {

namespace {
constexpr int64_t kStaleBatteryS = 5 * 60, kStaleSolarS = 2 * 60, kStaleHeaterS = 5 * 60;
constexpr int64_t kStaleFridgeS = 3 * 60, kStalePropaneS = 15 * 60, kStaleDishS = 3 * 60, kStaleAirS = 2 * 60;
constexpr int64_t kStaleFanS = 3 * 60;
constexpr int64_t kStaleDishWattsS = 20 * 60;  // read every 15 min

int16_t clamp16(double v) {
    if (std::isnan(v)) return kUnknown;
    return int16_t(std::lround(std::max(-32767.0, std::min(32767.0, v))));
}

bool fresh(Millis at, int64_t maxS, Millis now) {
    const int64_t a = ageS(at, now);
    return a >= 0 && a <= maxS;
}
}  // namespace

Sample takeSample(const VanState& v, Millis now) {
    Sample s;
    s.upMin = int32_t(now / kMinute);
    s.batterySoc = s.batteryCentiV = s.batteryDeciA = kUnknown;
    s.solarW = s.solarYieldDaWh = s.fridgeDeciF = s.propaneMM = s.heaterRoom = s.dishLatencyMs = s.co2Ppm = s.fanSpeed =
        s.dishDeciW = s.fanDeciW = kUnknown;
    s.heaterState = s.heaterFlags = s.dishState = s.fanMode = s.chargerState = 0xFF;

    if (v.battery && fresh(v.batteryAt, kStaleBatteryS, now)) {
        s.batterySoc = int16_t(v.battery->socPercent);
        s.batteryCentiV = clamp16(v.battery->volts * 100);
        s.batteryDeciA = clamp16(v.battery->amps * 10);
    }
    if (v.solar && fresh(v.solarAt, kStaleSolarS, now)) {
        if (v.solar->pvW) s.solarW = clamp16(*v.solar->pvW);
        if (v.solar->chargeState) s.chargerState = uint8_t(*v.solar->chargeState);
        if (v.solar->yieldWh) s.solarYieldDaWh = clamp16(*v.solar->yieldWh / 10.0);
    }
    if (v.fridge && v.fridge->temperatureC && fresh(v.fridgeAt, kStaleFridgeS, now))
        s.fridgeDeciF = clamp16((*v.fridge->temperatureC * 9 / 5 + 32) * 10);
    if (v.propaneTrustedMM && fresh(v.propaneTrustedAt, kStalePropaneS, now))
        s.propaneMM = clamp16(*v.propaneTrustedMM);
    if (v.heater && fresh(v.heaterAt, kStaleHeaterS, now)) {
        s.heaterState = uint8_t(v.heater->machineState);
        s.heaterFlags = uint8_t((v.heater->thermostatMode ? 1 : 0) | (v.heater->isOn() ? 2 : 0));
        if (v.heaterSensors && v.heaterSensors->roomTemp) s.heaterRoom = clamp16(*v.heaterSensors->roomTemp);
    }
    if (v.air && fresh(v.airAt, kStaleAirS, now)) s.co2Ppm = clamp16(v.air->co2Ppm);
    if (v.fan && fresh(v.fanAt, kStaleFanS, now)) {
        s.fanSpeed = int16_t(v.fan->speed), s.fanMode = uint8_t(v.fan->mode);
        s.fanDeciW = clamp16(v.fan->watts * 10);
    }
    if (v.dish && fresh(v.dishAt, kStaleDishS, now)) {
        s.dishState = uint8_t(v.dish->state);
        if (v.dish->latencyMs) s.dishLatencyMs = clamp16(*v.dish->latencyMs);
        if (v.dish->powerAvgW && fresh(v.dishWattsAt, kStaleDishWattsS, now))
            s.dishDeciW = clamp16(*v.dish->powerAvgW * 10);
    }
    return s;
}

std::optional<int> usedW(const Sample& s) {
    if (s.solarW == kUnknown || s.batteryCentiV == kUnknown || s.batteryDeciA == kUnknown) return std::nullopt;
    return int(std::lround(s.solarW - s.batteryCentiV / 100.0 * (s.batteryDeciA / 10.0)));
}

DaySpan today(int64_t now, int64_t upS) {
    const time_t t = time_t(now);
    struct tm local;
    localtime_r(&t, &local);
    auto at = [&](int days, int hour = 0) {
        struct tm m = {};
        m.tm_year = local.tm_year, m.tm_mon = local.tm_mon, m.tm_mday = local.tm_mday + days;
        m.tm_hour = hour, m.tm_isdst = -1;
        return int64_t(mktime(&m));
    };
    DaySpan d;
    d.startsAt = at(0), d.endsAt = at(1);
    d.minutes = int32_t((d.endsAt - d.startsAt) / 60);
    // The first whole minute since boot that isn't before then (often before boot: negative).
    auto upMin = [&](int64_t then) {
        const int64_t up = upS - (now - then);
        return int32_t(up > 0 ? (up + 59) / 60 : up / 60);
    };
    d.from = upMin(d.startsAt), d.fiveAm = upMin(at(0, 5));
    return d;
}

void SolarDay::during(int32_t upMin, int16_t daWh) {
    const bool nightBetween = !any_ && (last_ == kUnknown || upMin - lastMin_ >= kSolarNightMin);
    any_ = true;
    // It wavers down by a step now and then: only a real drop is a new start.
    const bool startedAgain = nightBetween || daWh == 0 || daWh < last_ - 2;
    if (startedAgain) sum_ += daWh;
    else if (daWh > last_) sum_ += daWh - last_;
    if (startedAgain || daWh > last_) last_ = daWh;
}

size_t restoreOlder(Ring<Sample>& ring, const Sample* older, size_t n, Sample* scratch) {
    // What the ring holds now, oldest first.
    const size_t have = ring.count();
    for (size_t i = 0; i < have; i++) ring.at(have - 1 - i, scratch[i]);
    const bool any = have > 0;
    const int32_t oldest = any ? scratch[0].upMin : INT32_MAX;
    size_t keep = 0;  // older rows that are older than everything held
    while (keep < n && older[keep].upMin < oldest) keep++;
    const size_t room = ring.capacity() > have ? ring.capacity() - have : 0;
    const size_t skip = keep > room ? keep - room : 0;  // the oldest go if it won't all fit
    ring.clear();
    for (size_t i = skip; i < keep; i++) ring.push(older[i]);
    for (size_t i = 0; i < have; i++) ring.push(scratch[i]);
    return keep - skip;
}

}  // namespace hub
