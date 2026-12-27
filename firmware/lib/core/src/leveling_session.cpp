#include "leveling_session.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>

namespace hub {

void LevelingSession::start(const std::string& id, Millis now) {
    *this = LevelingSession{};
    id_ = id, on_ = true;
    startedAt_ = lastSent_ = now;
}

bool LevelingSession::stop(const std::string& id) {
    if (!on_ || (!id.empty() && id != id_)) return false;
    on_ = false, why_ = "stopped";
    return true;
}

bool LevelingSession::update(Millis now, std::optional<bool> level) {
    if (!on_) return false;
    if (level) levelSince_ = *level ? std::optional<Millis>(levelSince_.value_or(now)) : std::nullopt;
    if (level && levelSince_ && now - *levelSince_ >= kLevelFor) why_ = "level";
    else if (now - startedAt_ >= kLevelingAtMost) why_ = "time";
    else return false;
    on_ = false;
    return true;
}

Millis LevelingSession::sent(Millis now) {
    const Millis gap = now - lastSent_;
    lastSent_ = now, longestGap_ = std::max(longestGap_, gap), readings_++;
    return gap;
}

std::string LevelingSession::summary(Millis now) const {
    char buf[80];
    snprintf(buf, sizeof buf, "after %d min, %d readings, at most %.1f s apart", int((now - startedAt_) / kMinute),
             readings_, double(longestGap_) / kSecond);
    return buf;
}

std::string levelingMessage(const std::string& id, const LevelPage& p, int freshS) {
    JsonDocument d;
    d["t"] = "leveling";
    d["id"] = id;
    d["on"] = true;
    const auto axis = [&](const char* key, const std::string& word, const std::string& value, bool level) {
        JsonObject o = d[key].to<JsonObject>();
        o["word"] = word;
        if (!value.empty()) o["value"] = value;
        o["level"] = level;
    };
    axis("head", p.headWord, p.headValue, p.headLevel);
    axis("ends", p.endsWord, p.endsValue, p.endsLevel);
    JsonArray blocks = d["blocks"].to<JsonArray>();
    for (int n : p.plan.layers) blocks.add(n);
    d["freshS"] = freshS;
    std::string out;
    serializeJson(d, out);
    return out;
}

std::string levelingOver(const std::string& id, const char* why) {
    JsonDocument d;
    d["t"] = "leveling";
    d["id"] = id;
    d["on"] = false;
    d["why"] = why;
    std::string out;
    serializeJson(d, out);
    return out;
}

}  // namespace hub
