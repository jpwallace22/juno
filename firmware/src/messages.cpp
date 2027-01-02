#include "messages.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_app_desc.h>

#include <cmath>
#include <mutex>

#include "clock.h"
#include "config.h"
#include "fan_messages.h"
#include "history.h"
#include "ota.h"
#include "press_messages.h"
#include "problem_watch.h"
#include "requests.h"
#include "readings.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

namespace hub::messages {

namespace {
using namespace juno;
const char* reset = "?";
HealthExtras addHealth;
}  // namespace

void setHealthContext(const char* resetReason, HealthExtras extras) {
    reset = resetReason;
    addHealth = std::move(extras);
}

// ---- Snapshot: one object per card, each with its age in seconds (null = never heard).

using readings::Device;

/// The card's warning (readings.h), when it has one: every screen shows this line as it is.
static void addWarning(JsonObject o, const std::string& w) {
    if (!w.empty()) o["warn"] = w;
}

/// `freshS`: how long the reading stays fresh on its schedule (readings::freshFor). Juno compares it
/// with the reading's age, so it stays right however old the snapshot is (the server keeps the last
/// one while Starlink is off). Every screen dims what's past it.
static void addFresh(JsonObject o, Device d, Millis at, Millis now) {
    (void)at, (void)now;
    o["freshS"] = readings::freshFor(d) / kSecond;
}

static void addAge(JsonObject o, Millis at, Millis now) {
    if (at) o["age"] = ageS(at, now);
    else o["age"] = nullptr;
}

void buildSnapshot(JsonObject s) {
    const Millis now = nowMs();
    std::lock_guard<std::mutex> lock(stateMu);
    const VanState& v = state;
    if (v.battery) {
        JsonObject b = s["battery"].to<JsonObject>();
        b["soc"] = v.battery->socPercent;
        b["v"] = v.battery->volts;
        b["a"] = v.battery->amps;
        b["ah"] = v.battery->remainingAh;
        b["cap"] = v.battery->capacityAh;
        b["tC"] = v.battery->cellTempC;
        JsonArray cells = b["cells"].to<JsonArray>();
        for (int mv : v.battery->cellMillivolts) cells.add(mv);
        b["fault"] = v.battery->faultFlags;
        b["cycles"] = v.battery->cycles;
        b["health"] = v.battery->healthPercent;
        if (const Used used = history::day().used; used.minutes) b["usedWh"] = used.wh, b["usedMin"] = used.minutes;
        addAge(b, v.batteryAt, now);
        // What every screen shows (readings.h): its colour, its time to full, and when it runs out.
        b["level"] = readings::levelName(readings::batteryLevel(v.battery->socPercent));
        const readings::BatteryEta e = readings::batteryEta(*v.battery);
        JsonObject eta = b["eta"].to<JsonObject>();
        eta["k"] = readings::etaName(e.kind);
        if (e.kind == readings::BatteryEta::Kind::toFull || e.kind == readings::BatteryEta::Kind::toEmpty)
            eta["h"] = std::round(e.hours * 10) / 10;
        if (const auto& out = v.runsOut) {
            JsonObject r = b["runsOut"].to<JsonObject>();
            r["k"] = out->never ? "never" : "at";
            if (!out->never) r["at"] = out->at, r["text"] = out->text;
            r["to"] = out->to;
            r["level"] = readings::levelName(out->level);
            if (out->forecastAgeS) r["forecastAge"] = out->forecastAgeS;
        }
        addFresh(b, Device::battery, v.batteryAt, now);
        addWarning(b, readings::batteryWarning(*v.battery));
    }
    if (v.solar) {
        JsonObject o = s["solar"].to<JsonObject>();
        if (v.solar->pvW) o["w"] = *v.solar->pvW;
        if (v.solar->chargeState) o["state"] = *v.solar->chargeState;
        if (const auto wh = history::day().solarWh) o["yieldWh"] = *wh;  // today's, not the charger's own count
        if (v.solar->volts) o["v"] = *v.solar->volts;
        if (v.solar->amps) o["a"] = *v.solar->amps;
        if (v.solar->error) o["err"] = *v.solar->error;
        if (v.solar->loadAmps) o["loadA"] = *v.solar->loadAmps;
        addAge(o, v.solarAt, now);
        addFresh(o, Device::solar, v.solarAt, now);
        addWarning(o, readings::solarWarning(*v.solar));
    }
    if (v.heater) {
        JsonObject h = s["heater"].to<JsonObject>();
        h["state"] = v.heater->machineState;
        h["on"] = v.heater->isOn();
        h["thermo"] = v.heater->thermostatMode;
        h["set"] = v.heater->setTemp;
        h["f"] = v.heater->fahrenheit;
        h["setLo"] = v.heater->lowest(), h["setHi"] = v.heater->highest();  // where holding - or + stops
        h["gear"] = v.heater->gear;
        h["fault"] = v.heater->fault;
        if (v.heaterSensors && v.heaterSensors->roomTemp) h["room"] = *v.heaterSensors->roomTemp;
        if (v.heaterSensors && v.heaterSensors->supplyVolts) h["v"] = *v.heaterSensors->supplyVolts;
        if (v.heaterSensors && v.heaterSensors->altitude) h["alt"] = *v.heaterSensors->altitude;
        addAge(h, v.heaterAt, now);
        addFresh(h, Device::heater, v.heaterAt, now);
        addWarning(h, readings::heaterWarning(*v.heater));
        if (v.heaterWant.any()) write(h["want"].to<JsonObject>(), v.heaterWant);
    }
    if (v.propane) {
        JsonObject p = s["propane"].to<JsonObject>();
        if (v.propaneTrustedMM) {
            p["mm"] = *v.propaneTrustedMM;
            // The hub is the source of the tank model (its settings hold the full mark): Juno shows these.
            const PropaneTank tank = hub::settings::tank();
            const double full = tank.fraction(*v.propaneTrustedMM);
            p["pct"] = int(std::lround(full * 100));
            p["level"] = readings::levelName(readings::propaneLevel(int(std::lround(full * 100))));
            p["lb"] = std::round(full * tank.capacityLb * 10) / 10;
        }
        p["q"] = v.propane->quality;
        p["tC"] = v.propane->temperatureC;
        p["batV"] = v.propane->batteryVolts;
        p["tx"] = v.propane->tiltX;
        p["ty"] = v.propane->tiltY;
        p["id"] = v.propane->sensorID;
        if (v.propaneTrustedAt) p["mmAge"] = ageS(v.propaneTrustedAt, now);
        addAge(p, v.propaneAt, now);
        addFresh(p, Device::propane, v.propaneAt, now);
    }
    if (v.fridge && v.fridge->temperatureC) {
        JsonObject f = s["fridge"].to<JsonObject>();
        f["f"] = *v.fridge->temperatureC * 9 / 5 + 32;
        f["state"] = readings::fridgeName(readings::fridgeState(*v.fridge->temperatureC * 9 / 5 + 32));
        // Today's low and high, from the hub's history: °F and how long ago (s), so they
        // don't need the hub's clock.
        const FridgeExtremes x = history::fridgeExtremes();
        const int64_t nowMin = int64_t(now / kMinute);
        for (auto [key, e] : {std::pair{"lo", x.low}, std::pair{"hi", x.high}}) {
            if (!e.known()) continue;
            JsonObject o = f[key].to<JsonObject>();
            o["f"] = e.deciF / 10.0;
            o["agoS"] = (nowMin > e.upMin ? nowMin - e.upMin : 0) * 60;
        }
        if (v.fridge->humidityPercent) f["rh"] = *v.fridge->humidityPercent;
        if (v.fridge->batteryPercent) f["bat"] = *v.fridge->batteryPercent;
        addAge(f, v.fridgeAt, now);
        addFresh(f, Device::fridge, v.fridgeAt, now);
    }
    if (v.dish) {
        // Same shape as JunoKit's Starlink.Summary (Codable), plus "age".
        static const char* kStates[] = {"online", "obstructed", "noSignal", "offline", "accountIssue"};
        const auto& x = *v.dish;
        JsonObject d = s["starlink"].to<JsonObject>();
        d["state"] = kStates[int(x.state)];
        if (x.latencyMs) d["latencyMs"] = *x.latencyMs;
        if (x.upFraction) d["upFraction"] = *x.upFraction;
        d["dishUptimeS"] = x.dishUptimeS;
        if (x.obstructedFraction) d["obstructedFraction"] = *x.obstructedFraction;
        if (x.packetLoss) d["packetLoss"] = *x.packetLoss;
        if (x.downlinkBps) d["downlinkBps"] = *x.downlinkBps;
        if (x.powerNowW) d["powerNowW"] = *x.powerNowW;
        if (x.powerAvgW) d["powerAvgW"] = *x.powerAvgW;
        if (x.powerMinW) d["powerMinW"] = *x.powerMinW;
        if (x.powerMaxW) d["powerMaxW"] = *x.powerMaxW;
        JsonArray drops = d["dropouts"].to<JsonArray>();
        for (const auto& o : x.dropouts) {
            JsonObject j = drops.add<JsonObject>();
            j["cause"] = o.cause;
            j["count"] = o.count;
            j["seconds"] = o.seconds;
        }
        if (!x.alert.empty()) d["alert"] = x.alert;
        addWarning(d, readings::dishWarning(x));
        addAge(d, v.dishAt, now);
        addFresh(d, Device::dish, v.dishAt, now);
    } else if (v.dishLost) {
        // Known right now, so its age is 0. The fields Juno's Summary can't do without are there, empty.
        JsonObject d = s["starlink"].to<JsonObject>();
        d["state"] = "offline";
        d["dishUptimeS"] = 0;
        (void)d["dropouts"].to<JsonArray>();
        d["age"] = 0;
        addFresh(d, Device::dish, now, now);
    }
    // The data used this billing month, by Starlink's own count.
    if (v.usage || v.signInEnded) {
        JsonObject o = s["usage"].to<JsonObject>();
        if (v.usage) {
            o["gb"] = std::round(v.usage->gb * 10) / 10;
            if (v.usage->limitGB > 0) o["limitGB"] = v.usage->limitGB;
            o["pct"] = v.usage->pct;
            o["from"] = v.usage->from, o["to"] = v.usage->to;
        }
        if (v.signInEnded) o["ended"] = true;
        addAge(o, v.usageAt, now);
        addFresh(o, Device::usage, v.usageAt, now);
    }
    if (v.fan) {
        JsonObject o = s["fan"].to<JsonObject>();
        fan::write(o, *v.fan);
        addAge(o, v.fanAt, now);
        addFresh(o, Device::fan, v.fanAt, now);
    }
    // The hub's own sensors (CO2 and tilt, on the board's I2C socket): absent until they've read.
    if (v.air) {
        JsonObject o = s["air"].to<JsonObject>();
        o["co2"] = v.air->co2Ppm;
        o["word"] = airWord(v.air->co2Ppm);  // "Fresh", "Good", "Stuffy", "Poor", "Bad" (the screen's)
        o["level"] = readings::levelName(readings::airLevel(v.air->co2Ppm));
        o["tC"] = std::round(v.air->tempC * 10) / 10;
        o["rh"] = std::round(v.air->humidityPercent);
        addAge(o, v.airAt, now);
        addFresh(o, Device::air, v.airAt, now);
    }
    if (v.tilt) {
        JsonObject o = s["tilt"].to<JsonObject>();
        o["x"] = std::round(v.tilt->x * 1000) / 1000;
        o["y"] = std::round(v.tilt->y * 1000) / 1000;
        o["z"] = std::round(v.tilt->z * 1000) / 1000;
        addAge(o, v.tiltAt, now);
        addFresh(o, Device::tilt, v.tiltAt, now);
    }
}

/// The start of the name this build has in firmware/builds.
static const char* build() {
    static char id[9] = "";
    if (!id[0]) {
        const uint8_t* sha = esp_app_get_description()->app_elf_sha256;
        snprintf(id, sizeof id, "%02x%02x%02x%02x", sha[0], sha[1], sha[2], sha[3]);
    }
    return id;
}

void buildHealth(JsonObject h) {
    h["fw"] = kFirmware;
    h["build"] = build();
    h["up"] = nowMs() / kSecond;
    h["reset"] = reset;
    h["heapKB"] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    h["heapLowKB"] = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024;
    h["psramKB"] = ESP.getFreePsram() / 1024;
    h["chipC"] = std::round(temperatureRead());
    h["history"] = history::count();
    h["wifi"] = WiFi.RSSI();
    h["confirmed"] = !ota::pendingVerify();
#ifdef HUB_BENCH
    h["bench"] = true;  // mock van data
#endif
    if (addHealth) addHealth(h);
}

void buildDay(JsonObject d) {
    const Day day = history::day();
    d["bucketMin"] = 24 * 60 / 48;
    if (day.today.known()) d["from"] = day.today.startsAt, d["to"] = day.today.endsAt;
    auto series = [&](const char* key, const Series& s, double scale) {
        JsonObject o = d[key].to<JsonObject>();
        JsonArray p = o["p"].to<JsonArray>();
        for (int16_t v : s.points) {
            if (v == kUnknown) p.add(nullptr);
            else if (scale == 1) p.add(v);
            else p.add(std::round(v / scale * 10) / 10);
        }
        if (s.known()) {
            if (scale == 1) o["lo"] = s.lo, o["hi"] = s.hi;
            else o["lo"] = s.lo / scale, o["hi"] = s.hi / scale;
        }
    };
    series("battery", day.battery, 1);
    series("inside", day.inside, 1);
    series("solar", day.solar, 1);
    if (!day.solarToday.points.empty()) {
        JsonObject o = d["solar"]["today"].to<JsonObject>();
        JsonArray p = o["p"].to<JsonArray>();
        for (int16_t v : day.solarToday.points) v == kUnknown ? p.add(nullptr) : p.add(v);
        o["top"] = day.solarToday.top;
    }
    series("fridge", day.fridge, 10);
    series("air", day.air, 1);  // CO2 ppm
    if (day.fan.drawn()) series("fan", day.fan, 10);
    std::optional<usage::Month> month;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        month = state.usage;
    }
    if (!month) return;
    JsonObject o = d["usage"].to<JsonObject>();
    JsonArray days = o["days"].to<JsonArray>();
    for (float gb : month->days) days.add(std::round(gb * 10) / 10);
    o["start"] = month->startsAt;
    o["length"] = month->length;
    o["hi"] = std::round(month->high * 10) / 10;
}

// ---- Whole messages

static std::string written(const JsonDocument& d) {
    std::string out;
    serializeJson(d, out);
    return out;
}

std::string day() {
    JsonDocument d;
    d["t"] = "day";
    buildDay(d.as<JsonObject>());
    return written(d);
}

std::string settings() {
    JsonDocument d;
    deserializeJson(d, hub::settings::json());
    d["t"] = "settings";
    return written(d);
}

std::string problemKinds() {
    JsonDocument d;
    d["t"] = "problemKinds";
    problems::catalogue(d["kinds"].to<JsonArray>());
    return written(d);
}

std::string snapshot(const char* type, bool keep) {
    JsonDocument d;
    d["t"] = type;
    if (keep) d["keep"] = true;
    d["at"] = clock::synced() ? uint32_t(time(nullptr)) : 0;
    JsonObject s = d["s"].to<JsonObject>();
    requests::write(s["presses"].to<JsonObject>());  // before the devices: an ended press's result is in the state
    buildSnapshot(s);
    buildHealth(d["h"].to<JsonObject>());  // small; keeps Juno's hub card current while watching
    return written(d);
}

}  // namespace hub::messages
