#include "log.h"
#include "settings.h"

#include <ArduinoJson.h>
#include <Preferences.h>

#include <mutex>

#include "clock.h"
#include "console.h"
#include "hub_settings.h"
#include "uptime.h"

namespace hub::settings {

namespace {
std::mutex mu;
SettingsStore store;
Preferences prefs;  // the same keys the uplink used before settings had a module of their own

void save() {
    prefs.putUInt("cfgV", store.version());
    prefs.putString("cfg", store.json().c_str());
}

void apply() {
    clock::setTimezone(store.tz());  // empty: the default
}

/// Unix seconds, 0 if the hub doesn't know the time.
uint32_t now() { return clock::synced() ? uint32_t(time(nullptr)) : 0; }
}  // namespace

void begin() {
    std::lock_guard<std::mutex> lock(mu);
    prefs.begin("uplink", false);
    const String stored = prefs.getString("cfg", "");
    if (stored.length()) store.load(stored.c_str());
    apply();
    console.printf("settings: v%lu %s\n", (unsigned long)store.version(), store.json().c_str());
}

void poll() {
    if (!clock::synced()) return;
    std::lock_guard<std::mutex> lock(mu);
    if (!store.dateEdits([](Millis up) { return clock::epochForUptime(int64_t(up / kSecond)); })) return;
    save();
    log::info("settings: what was changed before the hub knew the time is dated");
}

bool fromServer(const std::string& json, bool timed) {
    std::lock_guard<std::mutex> lock(mu);
    if (!store.fromServer(json, timed, now())) return false;
    save();
    apply();
    log::info("settings: v%lu %s the server's", (unsigned long)store.version(), timed ? "with" : "is");
    return true;
}

bool edit(const std::string& json, const char* by) {
    std::lock_guard<std::mutex> lock(mu);
    if (!store.edit(json, now(), nowMs())) return false;
    save();
    apply();
    log::info("settings: v%lu from %s: %s", (unsigned long)store.version(), by, json.c_str());
    return true;
}

std::set<std::string> notifyOff() {
    std::lock_guard<std::mutex> lock(mu);
    std::set<std::string> off;
    JsonDocument d;
    if (deserializeJson(d, store.json())) return off;
    for (JsonPair p : d["notify"].as<JsonObject>())
        if (!p.value().as<bool>()) off.insert(p.key().c_str());
    return off;
}

void setNotify(const std::string& key, bool on, const char* by) {
    JsonDocument d;
    d["notifySet"][key] = on;
    std::string json;
    serializeJson(d, json);
    edit(json, by);
}

uint32_t version() {
    std::lock_guard<std::mutex> lock(mu);
    return store.version();
}

std::string json() {
    std::lock_guard<std::mutex> lock(mu);
    return store.json();
}

PropaneTank tank() {
    std::lock_guard<std::mutex> lock(mu);
    PropaneTank t;
    t.fullMM = store.propaneFullMM(t.fullMM);
    return t;
}

int screenSleepMin() {
    std::lock_guard<std::mutex> lock(mu);
    return store.screenSleepMin();
}

std::optional<Tilt> level() {
    std::lock_guard<std::mutex> lock(mu);
    return store.level();
}

bool keep() {
    std::lock_guard<std::mutex> lock(mu);
    return store.keep();
}

std::string propaneSensor() {
    std::lock_guard<std::mutex> lock(mu);
    return store.propaneSensor();
}

}  // namespace hub::settings
