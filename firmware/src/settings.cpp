#include "settings.h"

#include <Preferences.h>

#include <mutex>

#include "clock.h"
#include "console.h"
#include "hub_settings.h"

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
    const std::string tz = store.tz();
    if (!tz.empty()) clock::setTimezone(tz);
}
}  // namespace

void begin() {
    std::lock_guard<std::mutex> lock(mu);
    prefs.begin("uplink", false);
    const String stored = prefs.getString("cfg", "");
    if (stored.length()) store.load(stored.c_str());
    apply();
    console.printf("settings: v%lu %s\n", (unsigned long)store.version(), store.json().c_str());
}

bool fromServer(const std::string& json) {
    std::lock_guard<std::mutex> lock(mu);
    if (!store.fromServer(json)) return false;
    save();
    apply();
    console.printf("settings: v%lu from the server\n", (unsigned long)store.version());
    return true;
}

bool edit(const std::string& json, const char* by) {
    std::lock_guard<std::mutex> lock(mu);
    if (!store.edit(json)) return false;
    save();
    apply();
    console.printf("settings: v%lu from %s: %s\n", (unsigned long)store.version(), by, json.c_str());
    return true;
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

std::string propaneSensor() {
    std::lock_guard<std::mutex> lock(mu);
    return store.propaneSensor();
}

}  // namespace hub::settings
