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

double SettingsStore::number(const char* key, double fallback) const {
    JsonDocument d;
    deserializeJson(d, json_);
    return d[key].is<double>() ? d[key].as<double>() : fallback;
}

std::string SettingsStore::tz() const {
    JsonDocument d;
    deserializeJson(d, json_);
    return d["tz"] | "";
}

}  // namespace hub
