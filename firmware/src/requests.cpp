#include "requests.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "command_id.h"
#include "fan_messages.h"
#include "log.h"
#include "longest_waits.h"
#include "roof_fan.h"
#include "state.h"
#include "uptime.h"
#include "waits.h"

namespace hub::requests {

namespace {
using Dev = PressList::Dev;
using St = PressList::St;

std::mutex mu;  // everything here; taken before stateMu, never after
HeaterTarget target;
PressList list;
bool ready = false;
std::atomic<uint32_t> changes{0};
Millis waitingSince = 0;  // the oldest press for the heater that no frame has gone out for; 0: none

/// The heater's, until the log has how it ended.
struct Open {
    std::string id;  // pressId
    std::string shortId;
    Millis at = 0;
};
std::vector<Open> open;

/// `mu` is held. Every screen draws from the state.
void changed() {
    changes = list.version();
    std::lock_guard<std::mutex> lock(stateMu);
    state.heaterWant = target.want();
}

/// `mu` is held. Why it can't be taken; empty: it was.
std::string takeHeater(const std::string& id, const std::string& json, Millis now, Millis at) {
    JsonDocument d;
    if (deserializeJson(d, json)) return "bad command";
    const HeaterWant w = readHeaterCommand(d.as<JsonVariantConst>());
    if (!w.any()) return "nothing to do";
    if (!ready) return "heater-not-responding";
    list.take(id, Dev::heater, HeaterTarget::partsOf(w), target.ask(w), now);
    if (!waitingSince) waitingSince = at;
    return "";
}
}  // namespace

std::string take(const uplink::Command& c) {
    const std::string id = c.id.empty() ? uplink::newCommandId() : c.id, brief = shortId(id);
    const bool fan = !c.fan.empty();
    const Millis now = nowMs(), at = c.at ? c.at : now;
    log::info("cmd %s: %s %s from %s", brief.c_str(), fan ? "fan" : "heater", (fan ? c.fan : c.heater).c_str(),
              c.from.c_str());
    if (c.made && isLate(*c.made, now))
        log::warn("cmd %s: made %.1f s ago", brief.c_str(), (double(now) - double(*c.made)) / 1000);
    std::lock_guard<std::mutex> lock(mu);
    std::string why = c.made && isLate(*c.made, now) ? "late" : "";
    if (fan && why.empty()) {
        rooffan::Asked a = rooffan::command(brief, c.fan, at);
        if (a.why.empty()) {
            list.take(id, Dev::fan, a.parts, a.over, now);
            if (a.already) list.met(Dev::fan, a.parts);
        } else {
            list.refuse(id, Dev::fan, a.why, now);
            log::warn("cmd %s: refused: %s", brief.c_str(), a.why.c_str());
        }
        changed();
        return id;
    }
    if (why.empty()) why = takeHeater(id, c.heater, now, at);
    if (!why.empty()) list.refuse(id, fan ? Dev::fan : Dev::heater, why, now);
    open.push_back({pressId(id), brief, at});
    changed();
    return id;
}

Taken heater(const std::string& json) {
    Taken t;
    t.id = take({"", "the hub's screen", json, ""});
    std::lock_guard<std::mutex> lock(mu);
    t.want = target.want();
    return t;
}

fan::View fan(const fan::Request& q) {
    JsonDocument d;
    fan::write(d.to<JsonObject>(), q);
    std::string json;
    serializeJson(d, json);
    take({"", "the hub's screen", "", json});
    return rooffan::now();
}

void fanMoved() {
    std::lock_guard<std::mutex> lock(mu);  // so none is being taken
    if (!list.working(Dev::fan)) return;
    const fan::View v = rooffan::now();
    if (v.busy) return;
    if (v.note.empty()) list.met(Dev::fan, fan::kAllParts);
    else list.failed(Dev::fan, fan::kAllParts, v.note == "fan not responding" ? "fan-not-responding" : v.note);
    changed();
}

std::optional<PressList::Press> how(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu);
    return list.find(id);
}

void write(JsonObject o) {
    const auto at = uplink::serverTime();
    std::lock_guard<std::mutex> lock(mu);
    write(o, list, nowMs(), at);
}

uint32_t version() { return changes; }

bool busy() {
    std::lock_guard<std::mutex> lock(mu);
    return !target.empty() || !open.empty();
}

void poll() {
    std::lock_guard<std::mutex> lock(mu);
    for (const auto& p : list.ended()) {
        const auto o = std::find_if(open.begin(), open.end(), [&](const Open& x) { return x.id == p.id; });
        if (o == open.end()) continue;
        const double s = (nowMs() - o->at) / 1000.0;
        const char* id = o->shortId.c_str();
        if (p.st == St::done) log::info("cmd %s: done in %.1f s", id, s);
        else if (p.st == St::overtaken) log::info("cmd %s: overtaken after %.1f s", id, s);
        else log::warn("cmd %s: %s after %.1f s: %s", id, p.st == St::refused ? "refused" : "failed", s, p.why.c_str());
        open.erase(o);
    }
}

// ---- The heater

void heaterReady() {
    std::lock_guard<std::mutex> lock(mu);
    ready = true;
}

bool heaterWanted() {
    std::lock_guard<std::mutex> lock(mu);
    return !target.empty();
}

void heaterRead(const juno::velit::Status& s) {
    std::lock_guard<std::mutex> lock(mu);
    const auto r = target.read(s, nowMs());
    if (!r.met && !r.failed) return;
    list.met(Dev::heater, r.met);
    list.failed(Dev::heater, r.failed, "no change");
    if (target.empty()) waitingSince = 0;
    changed();
}

std::optional<HeaterTarget::Frame> heaterNext() {
    std::lock_guard<std::mutex> lock(mu);
    return target.next();
}

void heaterSent(uint8_t parts) {
    std::lock_guard<std::mutex> lock(mu);
    target.sent(parts, nowMs());
    if (waitingSince) longestWaits.add(LongestWaits::Kind::press, nowMs() - waitingSince);
    waitingSince = 0;
}

void heaterLost() {
    std::lock_guard<std::mutex> lock(mu);
    list.failed(Dev::heater, target.drop(), "heater-not-responding");
    waitingSince = 0;
    changed();
}

}  // namespace hub::requests
