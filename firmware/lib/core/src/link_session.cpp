#include "link_session.h"

#include <ArduinoJson.h>

#include "command_id.h"

namespace hub {

namespace {
/// Compares without stopping at the first difference, so timing doesn't reveal how much matched.
bool sameToken(const std::string& a, const std::string& b) {
    if (a.empty() || a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); i++) diff |= uint8_t(a[i]) ^ uint8_t(b[i]);
    return diff == 0;
}
}  // namespace

LinkSession::Reply LinkSession::onMessage(const std::string& json) {
    Reply r;
    JsonDocument d;
    if (deserializeJson(d, json)) return r.note = "unreadable message", r;
    const std::string t = d["t"] | "";

    if (t == "hello") {
        if (!sameToken(d["token"] | "", token_)) return r.note = "hello with a wrong token", r;
        authed_ = live_ = true;
        leveling_ = false;  // the app says so again
        client_ = d["client"] | "app";
        install_ = d["install"] | "";
        r.welcome = true;
        r.note = "hello from " + client_;
        return r;
    }

    if (t == "cmd") {
        if (!authed_) {
            JsonDocument a;
            a["t"] = "ack";
            a["id"] = d["id"] | "";
            a["ok"] = false;
            a["why"] = "not-authorized";
            serializeJson(a, r.immediate);
            r.note = "cmd " + shortId(d["id"] | "") + " before hello: refused";
            return r;
        }
        r.runCommand = true;
        r.commandId = d["id"] | "";
        if (!d["fan"].isNull()) serializeJson(d["fan"], r.fan);
        else serializeJson(d["heater"], r.heater);
        return r;
    }

    if (!authed_) return r.note = "'" + t + "' before hello: ignored", r;

    if (t == "live") {
        live_ = d["on"] | false;
        r.note = (live_ ? "live on (" : "live off (") + client_ + ")";
        return r;
    }
    if (t == "leveling") {
        const std::string id = d["id"] | "";
        const bool on = d["on"] | false;
        if (on && id.empty()) return r.note = "leveling without an id: ignored", r;
        leveling_ = on;
        using L = Leveling;
        r.leveling = {!on ? L::stop : (d["resume"] | false) ? L::resume : L::start, id};
        return r;
    }
    if (t == "settings") {
        r.settings = json;
        return r;
    }
    if (t == "told") {  // a problem the phone showed itself (docs/NOTIFICATIONS.md)
        if (!d["episode"].is<long>()) return r.note = "told without an episode", r;
        r.told = d["episode"].as<long>();
        r.toldId = d["id"] | "";
        return r;
    }
    r.note = "'" + t + "' not handled yet";
    return r;
}

}  // namespace hub
