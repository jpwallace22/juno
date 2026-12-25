#include "fan_messages.h"

#include <cmath>
#include <cstring>

namespace hub::fan {

namespace {
constexpr const char* kModes[] = {"off", "vent", "auto", "manual"};  // by Mode

/// Reads `o[key]` if it's there; false if it's there but isn't a T.
template <typename T>
bool read(JsonObjectConst o, const char* key, std::optional<T>& out) {
    const JsonVariantConst v = o[key];
    if (v.isNull()) return true;
    if (!v.is<T>()) return false;
    out = v.as<T>();
    return true;
}
}  // namespace

void write(JsonObject o, const View& v) {
    o["mode"] = kModes[int(v.mode)];
    o["running"] = v.running;
    o["speed"] = v.speed;
    o["lidOpen"] = v.lidOpen;
    o["airOut"] = v.airOut;
    o["set"] = v.setTemp;
    o["timerS"] = v.timerLeftS;
    JsonArray steps = o["timerSteps"].to<JsonArray>();  // the hub's, so no screen keeps its own list
    for (int s = kTimerEvery; s <= kTimerMost; s += kTimerEvery) steps.add(s);
    o["w"] = std::round(v.watts * 10) / 10;
    o["busy"] = v.busy;
    o["resyncing"] = v.resyncing;
    if (!v.note.empty()) o["note"] = v.note;
}

void write(JsonObject o, const Request& q) {
    if (q.mode) o["mode"] = kModes[int(*q.mode)];
    if (q.speed) o["speed"] = *q.speed;
    if (q.airOut) o["airOut"] = *q.airOut;
    if (q.lidOpen) o["lidOpen"] = *q.lidOpen;
    if (q.setTemp) o["set"] = *q.setTemp;
    if (q.timerMin) o["timer"] = *q.timerMin;
    if (q.resync) o["resync"] = true;
}

Command readCommand(JsonVariantConst v) {
    constexpr const char* kBad = "bad command";
    if (!v.is<JsonObjectConst>()) return {std::nullopt, kBad};
    const JsonObjectConst o = v;
    Request q;
    std::optional<const char*> mode;
    std::optional<bool> resync;
    if (!read(o, "mode", mode) || !read(o, "speed", q.speed) || !read(o, "airOut", q.airOut) ||
        !read(o, "lidOpen", q.lidOpen) || !read(o, "set", q.setTemp) || !read(o, "timer", q.timerMin) ||
        !read(o, "resync", resync))
        return {std::nullopt, kBad};
    if (mode) {
        for (int i = 0; i < 4; i++)
            if (!std::strcmp(*mode, kModes[i])) q.mode = Mode(i);
        if (!q.mode) return {std::nullopt, kBad};
    }
    q.resync = resync.value_or(false);
    if (!q.mode && !q.speed && !q.airOut && !q.lidOpen && !q.setTemp && !q.timerMin && !q.resync)
        return {std::nullopt, "nothing to do"};
    return {q, ""};
}

}  // namespace hub::fan
