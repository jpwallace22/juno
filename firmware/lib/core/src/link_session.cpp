#include "link_session.h"

#include <ArduinoJson.h>

#include "command_id.h"

namespace hub {

namespace {
bool sameToken(const std::string& a, const std::string& b) {
    return !a.empty() && a.size() == b.size() &&
           juno::sameBytes(reinterpret_cast<const uint8_t*>(a.data()), reinterpret_cast<const uint8_t*>(b.data()),
                           a.size());
}
}  // namespace

void LinkSession::signedIn(JsonDocument& hello) {
    authed_ = live_ = true;
    client_ = hello["client"] | "app";
    install_ = hello["install"] | "";
}

/// Someone new, or the same app after it was restarted on a connection iOS kept: whoever was signed in no longer is.
LinkSession::Reply LinkSession::hello(const std::string& message, JsonDocument& d, const Hub& hub) {
    Reply r;
    authed_ = live_ = leveling_ = false;  // the app says again whether it's leveling
    proving_.reset(), seals_.reset();
    if (d["n"].is<const char*>()) {
        if (!key_) return r.letGo = true, r.note = "hello, but this hub has no Bluetooth key", r;
        JsonDocument p;
        p["t"] = "prove";
        p["n"] = hub.n;
        p["up"] = hub.up;
        p["boot"] = hub.boot;
        serializeJson(p, r.immediate);
        proving_ = Proving{message, signin::transcript(message, r.immediate)};
        const juno::Digest mine = signin::hubProof(*key_, proving_->transcript);
        r.immediate.append(reinterpret_cast<const char*>(mine.data()), mine.size());
        return r;
    }
    if (!sameToken(d["token"] | "", token_)) return r.note = "hello with a wrong token", r;
    signedIn(d);
    r.welcome = true;
    r.note = "hello from " + client_ + ", an older version";
    return r;
}

LinkSession::Reply LinkSession::proof(JsonDocument& d) {
    Reply r;
    if (!proving_ || !key_) return r.note = "proof without a hello: ignored", r;
    const Proving p = *proving_;
    const signin::Key key = *key_;
    proving_.reset();
    const auto given = signin::keyFrom(d["mac"] | "");
    const juno::Digest right = signin::appProof(key, p.transcript);
    if (!given || !juno::sameBytes(given->data(), right.data(), right.size()))
        return r.letGo = true, r.note = "wrong key: letting go", r;
    JsonDocument hello;
    deserializeJson(hello, p.hello);
    signedIn(hello);
    seals_.emplace(signin::sealKey(key, p.transcript));
    r.welcome = true;
    r.note = "hello from " + client_;
    return r;
}

LinkSession::Reply LinkSession::onMessage(const std::string& message, const Hub& hub) {
    Reply r;
    std::string json = message;
    const bool sealed = !message.empty() && message[0] == signin::kSealed;
    if (sealed) {
        auto opened = seals_ ? seals_->open(message) : std::nullopt;
        if (!opened) return r.note = "a message with a wrong seal: ignored", r;
        json = std::move(*opened);
    }
    JsonDocument d;
    if (deserializeJson(d, json)) return r.note = "unreadable message", r;
    const std::string t = d["t"] | "";

    if (!sealed && t == "hello") return hello(message, d, hub);
    if (!sealed && t == "proof") return proof(d);
    const bool allowed = authed_ && (sealed || !seals_);  // signed in with the key, only what's sealed counts

    if (t == "cmd") {
        if (!allowed) {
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
        if (d["made"].is<Millis>()) r.made = d["made"].as<Millis>();
        if (!d["fan"].isNull()) serializeJson(d["fan"], r.fan);
        else serializeJson(d["heater"], r.heater);
        return r;
    }

    if (!allowed) return r.note = "'" + t + "' before hello: ignored", r;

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
