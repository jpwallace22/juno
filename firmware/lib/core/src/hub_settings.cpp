#include "hub_settings.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <vector>

namespace hub {

namespace {
constexpr const char* kSwitch = "notify/";  // each notification switch is a setting of its own
constexpr size_t kSwitchLen = 7;

bool isSwitch(const std::string& name) { return name.rfind(kSwitch, 0) == 0; }

/// Fields that aren't settings themselves.
bool own(const std::string& k) {
    for (const char* o : {"t", "v", "times", "timesV", "notify", "notifySet"})
        if (k == o) return true;
    return false;
}

/// Reads an object; nothing if it isn't one.
void read(JsonDocument& d, const std::string& json) {
    if (deserializeJson(d, json) || !d.is<JsonObject>()) d.clear();
}

std::string written(const JsonDocument& d) {
    std::string out;
    serializeJson(d, out);
    return out;
}

uint32_t versionOf(const JsonDocument& c) { return c["v"] | 0u; }

/// Whether its times can be trusted. An older version changes `v` and leaves `timesV`.
bool dated(const JsonDocument& c) { return (c["timesV"] | 0u) == versionOf(c); }

bool isOff(JsonVariantConst on) { return on.is<bool>() && !on.as<bool>(); }

using Names = std::vector<std::string>;

void addNames(const JsonDocument& c, Names& to) {
    auto add = [&to](const std::string& n) {
        if (std::find(to.begin(), to.end(), n) == to.end()) to.push_back(n);
    };
    for (JsonPairConst p : c.as<JsonObjectConst>())
        if (!own(p.key().c_str())) add(p.key().c_str());
    for (JsonPairConst p : c["notify"].as<JsonObjectConst>())
        if (isOff(p.value())) add(std::string(kSwitch) + p.key().c_str());
    for (JsonPairConst p : c["times"].as<JsonObjectConst>()) add(p.key().c_str());
}

/// A setting's value; null: the default. For a switch, that's on.
JsonVariantConst value(const JsonDocument& c, const std::string& name) {
    if (!isSwitch(name)) return c[name];
    const JsonVariantConst on = c["notify"][name.substr(kSwitchLen)];
    return isOff(on) ? on : JsonVariantConst();
}

std::optional<uint32_t> timeOf(const JsonDocument& c, const std::string& name) {
    const JsonVariantConst t = c["times"][name];
    if (!t.is<uint32_t>()) return std::nullopt;
    return t.as<uint32_t>();
}

void put(JsonDocument& c, const std::string& name, JsonVariantConst x) {
    if (x.isNull()) return;
    if (isSwitch(name)) c["notify"][name.substr(kSwitchLen)] = false;
    else c[name] = x;
}

bool sameSettings(const JsonDocument& a, const JsonDocument& b) {
    Names all;
    addNames(a, all), addNames(b, all);
    return std::all_of(all.begin(), all.end(), [&](const std::string& n) {
        return timeOf(a, n) == timeOf(b, n) && value(a, n) == value(b, n);
    });
}
}  // namespace

std::string combineSettings(const std::string& hub, const std::string& server, uint32_t now) {
    JsonDocument h, s;
    read(h, hub), read(s, server);
    const uint32_t hv = versionOf(h), sv = versionOf(s), newer = std::max(hv, sv);
    Names all;
    addNames(h, all), addNames(s, all);

    JsonDocument out;
    out["v"] = newer;
    if (!dated(h) || !dated(s)) {
        // One was changed by a version that keeps no times: the higher version wins whole, and has times from now on. What
        // only the other had gets one too, or it would come back.
        const JsonDocument& won = hv >= sv ? h : s;
        if (dated(won)) return written(won);
        for (const auto& n : all) put(out, n, value(won, n));
        for (const auto& n : all) out["times"][n] = now;
        out["v"] = out["timesV"] = newer + 1;
        return written(out);
    }

    JsonDocument times;
    for (const auto& n : all) {
        const auto ht = timeOf(h, n), st = timeOf(s, n);
        const bool hubs = !st || (ht && (*ht == 0 || *ht >= *st));
        put(out, n, value(hubs ? h : s, n));
        std::optional<uint32_t> t = hubs ? ht : st;
        if (ht && *ht == 0) t = st && *st && value(h, n) == value(s, n) ? *st : now;  // someone was at the van
        if (t) times[n] = *t;
    }
    out["times"] = times;
    if (times.isNull()) out["times"].to<JsonObject>();
    out["timesV"] = newer;
    // A new version, unless this is what the one that's ahead has already.
    const bool isHubs = sameSettings(out, h), isServers = sameSettings(out, s);
    if (!((isHubs && isServers) || (isHubs && hv > sv) || (isServers && sv > hv))) out["v"] = out["timesV"] = newer + 1;
    return written(out);
}

std::string editSettings(const std::string& from, const std::string& change, uint32_t now) {
    JsonDocument was, asked;
    read(was, from), read(asked, change);
    JsonDocument to;  // the names changed, and what to
    for (JsonPairConst p : asked.as<JsonObjectConst>())
        if (!own(p.key().c_str())) to[p.key()] = p.value();
    auto turn = [&to](const std::string& key, bool off) {
        if (off) to[kSwitch + key] = false;
        else to[kSwitch + key] = nullptr;
    };
    if (!asked["notify"].isUnbound()) {
        const JsonVariantConst map = asked["notify"];
        auto differs = [&](const std::string& k) { return isOff(map[k]) != isOff(was["notify"][k]); };
        for (JsonPairConst p : was["notify"].as<JsonObjectConst>())
            if (differs(p.key().c_str())) turn(p.key().c_str(), isOff(map[p.key()]));
        for (JsonPairConst p : map.as<JsonObjectConst>())
            if (differs(p.key().c_str())) turn(p.key().c_str(), isOff(p.value()));
    }
    for (JsonPairConst p : asked["notifySet"].as<JsonObjectConst>()) turn(p.key().c_str(), isOff(p.value()));

    const uint32_t v = versionOf(was) + 1;
    const JsonObjectConst changed = to.as<JsonObjectConst>();
    Names all;
    addNames(was, all);
    JsonDocument out;
    out["v"] = v;
    for (const auto& n : all)
        if (changed[n].isUnbound()) put(out, n, value(was, n));
    for (JsonPairConst p : changed) put(out, p.key().c_str(), p.value());
    if (dated(was)) {
        JsonObject at = out["times"].to<JsonObject>();
        for (JsonPairConst p : was["times"].as<JsonObjectConst>()) at[p.key()] = p.value();
        // Later than what it replaces, whatever the other side's clock said: whoever made it saw that.
        for (JsonPairConst p : changed)
            at[p.key()] = now ? std::max(now, timeOf(was, p.key().c_str()).value_or(0) + 1) : 0;
        out["timesV"] = v;
    }
    return written(out);
}

void SettingsStore::set(std::string json) {
    json_ = std::move(json);
    JsonDocument d;
    read(d, json_);
    v_ = versionOf(d);
}

void SettingsStore::load(const std::string& json) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return;
    set(json);
}

bool SettingsStore::fromServer(const std::string& json, bool timed, uint32_t now) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return false;
    d.remove("t");
    if (!timed) {
        if (versionOf(d) <= v_) return false;
        set(written(d));
        return true;
    }
    const uint32_t before = v_;
    set(combineSettings(json_, written(d), now));
    return v_ != before;  // any difference is a new version
}

bool SettingsStore::edit(const std::string& json, uint32_t now, Millis up) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return false;
    // Dated as if the hub knew the time, only to see what the edit changes: those have it, and nothing else does.
    if (!now) {
        JsonDocument was, would;
        read(was, json_), read(would, editSettings(json_, json, UINT32_MAX / 2));
        for (JsonPairConst p : would["times"].as<JsonObjectConst>())
            if (timeOf(was, p.key().c_str()) != p.value().as<uint32_t>()) undated_[p.key().c_str()] = up;
    }
    set(editSettings(json_, json, now));
    return true;
}

bool SettingsStore::dateEdits(const std::function<uint32_t(Millis up)>& epochAt) {
    if (undated_.empty()) return false;
    JsonDocument d;
    read(d, json_);
    for (const auto& [name, up] : undated_)
        if (timeOf(d, name) == 0u) d["times"][name] = epochAt(up);
    undated_.clear();
    json_ = written(d);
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
