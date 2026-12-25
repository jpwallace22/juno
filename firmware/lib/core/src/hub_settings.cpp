#include "hub_settings.h"

#include <ArduinoJson.h>

namespace hub {

void SettingsStore::load(const std::string& json) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return;
    v_ = d["v"] | 0u;
    json_ = json;
}

bool SettingsStore::fromServer(const std::string& json) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return false;
    const uint32_t v = d["v"] | 0u;
    if (v <= v_) return false;
    d.remove("t");
    json_.clear();
    serializeJson(d, json_);
    v_ = v;
    return true;
}

bool SettingsStore::edit(const std::string& json) {
    JsonDocument change, cur;
    if (deserializeJson(change, json) || !change.is<JsonObject>()) return false;
    deserializeJson(cur, json_);
    for (JsonPair kv : change.as<JsonObject>()) {
        if (kv.key() == "t" || kv.key() == "v") continue;
        cur[kv.key()] = kv.value();
    }
    cur["v"] = ++v_;
    json_.clear();
    serializeJson(cur, json_);
    return true;
}

double SettingsStore::propaneFullMM(double fallback) const {
    JsonDocument d;
    deserializeJson(d, json_);
    const double mm = d["propaneFullMM"] | 0.0;
    return mm > 0 ? mm : fallback;
}

std::string SettingsStore::propaneSensor() const {
    JsonDocument d;
    deserializeJson(d, json_);
    return d["propaneSensor"] | "";
}

std::optional<Tilt> SettingsStore::level() const {
    JsonDocument d;
    deserializeJson(d, json_);
    JsonArrayConst a = d["level"];
    if (a.size() != 3) return std::nullopt;
    return Tilt{a[0] | 0.0, a[1] | 0.0, a[2] | 0.0};
}

bool SettingsStore::keep() const {
    JsonDocument d;
    deserializeJson(d, json_);
    return d["keep"] | true;
}

int SettingsStore::screenSleepMin() const {
    JsonDocument d;
    deserializeJson(d, json_);
    const int m = d["screenSleepMin"] | 2;
    return m < 0 ? 2 : m;
}

std::string SettingsStore::tz() const {
    JsonDocument d;
    deserializeJson(d, json_);
    return d["tz"] | "";
}

}  // namespace hub
