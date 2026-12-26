#ifdef HUB_BENCH
#include "mock.h"

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cmath>
#include <ctime>
#include <mutex>

#include "clock.h"
#include "state.h"
#include "uptime.h"

namespace hub::mock {

namespace {
using namespace juno;

constexpr Millis kEvery = 5 * kSecond;
Millis last = 0;

// The mock heater: what Juno's commands change.
velit::Status heaterStatus = [] {
    velit::Status s;
    s.machineState = 0;  // standby
    s.thermostatMode = true;
    s.setTemp = 68;
    s.fahrenheit = true;
    s.gear = 3;
    return s;
}();

double jitter(double amount) { return (double(esp_random() % 2001) / 1000.0 - 1.0) * amount; }

/// 0 at night, peaking at 1 at 1 pm. Uses the real clock once synced, uptime before that.
double daylight() {
    double hour;
    if (clock::synced()) {
        time_t t = time(nullptr);
        struct tm lt;
        localtime_r(&t, &lt);
        hour = lt.tm_hour + lt.tm_min / 60.0;
    } else {
        hour = std::fmod(nowMs() / double(kMinute), 24.0);  // a "day" every 24 minutes
    }
    return std::max(0.0, std::sin((hour - 7) / 12 * M_PI));
}

void refresh() {
    const Millis now = nowMs();
    const double sun = daylight();
    const double t = now / 1000.0;

    juno::victron::Solar solar;
    const int pvW = int(std::round(sun * 280 + (sun > 0 ? jitter(10) : 0)));
    solar.pvW = std::max(0, pvW);
    solar.chargeState = pvW > 5 ? 3 : 0;  // bulk, or off at night
    solar.volts = 13.3 + jitter(0.05);
    solar.amps = *solar.pvW / *solar.volts;
    static double yieldWh = 0;
    yieldWh += *solar.pvW * kEvery / 3600000.0;
    solar.yieldWh = int(yieldWh);
    solar.error = 0;

    juno::redodo::Reading battery;
    static double soc = 78;
    const double amps = *solar.amps - 4.5 + jitter(0.3);  // ~4.5 A of load
    soc = std::min(100.0, std::max(5.0, soc + amps * kEvery / 3600000.0 / 280 * 100));
    battery.socPercent = int(std::round(soc));
    battery.volts = 12.9 + soc / 100 * 0.5 + jitter(0.02);
    battery.amps = amps;
    battery.capacityAh = 280;
    battery.remainingAh = soc / 100 * 280;
    battery.cellMillivolts = {3310, 3312, 3309, 3311};
    for (int& mv : battery.cellMillivolts) mv += int(jitter(3));
    battery.cellTempC = 19;
    battery.mosfetTempC = 21;
    battery.cycles = 41;
    battery.healthPercent = 100;

    juno::velit::Sensors heaterSensors;
    heaterSensors.roomTemp = int(std::round(64 + 3 * std::sin(t / 900) + (heaterStatus.isOn() ? 4 : 0)));
    heaterSensors.supplyVolts = battery.volts;
    heaterSensors.altitude = 1200;

    juno::mopeka::Reading propane;
    propane.sensorType = 3;
    propane.levelMM = 240 + jitter(2);
    propane.quality = 3;
    propane.temperatureC = 12;
    propane.batteryVolts = 2.9;
    strcpy(propane.sensorID, "BENCH0");

    juno::bthome::Reading fridge;
    fridge.temperatureC = 3.5 + 1.2 * std::sin(t / 600) + jitter(0.1);  // compressor cycling
    fridge.humidityPercent = 62 + jitter(1);
    fridge.batteryPercent = 90;

    juno::starlink::Summary dish;
    dish.state = juno::starlink::State::online;
    dish.latencyMs = 38 + jitter(8);
    dish.upFraction = 0.995;
    dish.dishUptimeS = t + 3600;
    dish.obstructedFraction = 0.01;
    dish.packetLoss = 0.002;
    dish.downlinkBps = 2.0e6 + jitter(1.5e6);
    dish.powerNowW = 24 + jitter(3);
    dish.powerAvgW = 25;
    dish.powerMinW = 18;
    dish.powerMaxW = 34;

    usage::Month month;
    month.gb = 37.6, month.limitGB = 300, month.pct = 13, month.length = 31, month.high = 10.1;
    month.days = {0.5, 0, 2.2, 0.8, 0, 0, 0, 0, 0, 1, 3.7, 2.9, 10.1, 2.2, 1.9, 0.3, 3.9, 1.2, 0.3, 3.4, 2.4, 0.8};
    month.from = "Dec 4", month.to = "Jan 4";

    std::lock_guard<std::mutex> lock(stateMu);
    state.usage = month, state.usageAt = now;
    state.solar = solar, state.solarAt = now;
    state.battery = battery, state.batteryAt = now;
    state.heater = heaterStatus, state.heaterSensors = heaterSensors, state.heaterAt = now;
    state.propane = propane, state.propaneAt = now;
    state.propaneTrustedMM = propane.levelMM, state.propaneTrustedAt = now;
    state.fridge = fridge, state.fridgeAt = now;
    state.dish = dish, state.dishAt = now;
}
}  // namespace

void poll() {
    const Millis now = nowMs();
    if (last && now - last < kEvery) return;
    last = now;
    refresh();
}

uplink::CommandResult heater(const std::string& json) {
    uplink::CommandResult r;
    JsonDocument d;
    if (deserializeJson(d, json)) return r.why = "bad command", r;
    const bool thermostat = d["thermostat"] | heaterStatus.thermostatMode;
    if (d["on"].is<bool>()) {
        heaterStatus.machineState = d["on"].as<bool>() ? 1 : 0;
        heaterStatus.thermostatMode = thermostat;
    } else if (d["thermostat"].is<bool>()) {
        heaterStatus.thermostatMode = thermostat;
    }
    if (d["temp"].is<int>()) heaterStatus.setTemp = d["temp"].as<int>();
    if (d["gear"].is<int>()) heaterStatus.gear = d["gear"].as<int>();
    refresh();
    r.ok = true;
    JsonDocument h;
    h["state"] = heaterStatus.machineState;
    h["on"] = heaterStatus.isOn();
    h["thermo"] = heaterStatus.thermostatMode;
    h["set"] = heaterStatus.setTemp;
    h["gear"] = heaterStatus.gear;
    h["fault"] = heaterStatus.fault;
    serializeJson(h, r.heaterJson);
    return r;
}

std::string describe() {
    std::lock_guard<std::mutex> lock(stateMu);
    if (!state.battery) return "mock: starting";
    char buf[200];
    snprintf(buf, sizeof buf, "mock: battery %d %%  solar %d W  heater %s %d°  fridge %.1f °F  propane %.0f mm",
             state.battery->socPercent, state.solar->pvW.value_or(0), velit::stateName(state.heater->machineState),
             state.heater->setTemp, *state.fridge->temperatureC * 9 / 5 + 32, *state.propaneTrustedMM);
    return buf;
}

}  // namespace hub::mock
#endif
