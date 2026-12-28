#include "problem_watch.h"

#include <Arduino.h>
#include <Preferences.h>

#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>

#include "clock.h"
#include "console.h"
#include "history.h"
#include "log.h"
#include "problem_catalog.h"
#include "settings.h"
#include "state.h"
#include "uplink.h"
#include "uptime.h"

namespace hub::problems {

namespace {
constexpr Millis kCheckEvery = 5 * kSecond;

ProblemTracker tracker;
std::mutex mu;  // the tracker, and what phones were told
Millis lastCheck = 0;
Preferences prefs;
constexpr const char* kSaved = "now";

std::vector<Told> toldQueue;                // for the server
std::map<std::string, ShownById> onPhones;  // by install: what each has shown itself
constexpr size_t kMaxTold = 200;

uint32_t epoch() { return clock::synced() ? uint32_t(time(nullptr)) : 0; }

/// The van's time of day, "3:05 PM".
std::string timeOfDay(uint32_t at) {
    char t[16];
    const time_t tt = at;
    struct tm lt;
    localtime_r(&tt, &lt);
    strftime(t, sizeof t, "%l:%M %p", &lt);
    return t[0] == ' ' ? t + 1 : t;
}

/// What's wrong is in flash, so a power cut doesn't end it or start it again. Written only when it changes.
void save() {
    if (!tracker.toSave()) return;
    const std::string now = tracker.saved();
    static bool failed = false;  // logged once
    const bool ok = prefs.putBytes(kSaved, now.data(), now.size()) == now.size();
    if (!ok && !failed) log::error("problems: couldn't be saved (%u bytes)", unsigned(now.size()));
    failed = !ok;
}
}  // namespace

void begin(const char* resetReason, const char* crash) {
    std::lock_guard<std::mutex> lock(mu);
    addProblemCatalog(tracker, resetReason, crash);
    prefs.begin("problems", false);
    std::string saved(prefs.getBytesLength(kSaved), 0);
    if (!saved.empty()) prefs.getBytes(kSaved, saved.data(), saved.size());
    tracker.begin(uplink::bootId(), saved);
    for (const auto& p : tracker.active())
        log::info("problem %s: still on from before the restart (%s)", p.kind->key.c_str(), p.id.c_str());
}

void poll() {
    const Millis now = nowMs();
    if (lastCheck && now - lastCheck < kCheckEvery) {
        std::lock_guard<std::mutex> lock(mu);
        save();  // the server has heard something
        return;
    }
    lastCheck = now;
    VanState v;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        v = state;
    }
    const HistoryView h{[](size_t i, Sample& s) { return history::at(i, s); }, history::count(),
                        int32_t(now / kMinute)};
    std::vector<ProblemChange> changes;
    {
        std::lock_guard<std::mutex> lock(mu);
        changes = tracker.update({v, now, settings::tank(), h, epoch()});
        save();
    }
    for (const auto& c : changes)
        log::info("problem %s: %s (%s, %s)%s", changeTypeName(c.type), c.text.c_str(), c.kind->key.c_str(),
                  c.id.c_str(), c.toServer ? "" : ": came and went while offline, logs only");
}

uint32_t version() {
    std::lock_guard<std::mutex> lock(mu);
    return tracker.version();
}

void list(JsonObject out) {
    std::lock_guard<std::mutex> lock(mu);
    tracker.list(out, epoch(), timeOfDay);
}

void sent() {
    std::lock_guard<std::mutex> lock(mu);
    tracker.sent();
}

void had(JsonArrayConst ids) {
    std::vector<std::string> all;
    for (JsonVariantConst id : ids) all.push_back(id | "");
    std::lock_guard<std::mutex> lock(mu);
    tracker.had(all);
}

std::vector<Entry> entries() {
    std::lock_guard<std::mutex> lock(mu);
    std::vector<Entry> out;
    for (const auto& k : tracker.kinds()) out.push_back({k.key, k.group, k.groupTitle, k.name});
    return out;
}

void catalogue(JsonArray out) {
    std::lock_guard<std::mutex> lock(mu);
    for (const auto& k : tracker.kinds()) {
        JsonObject o = out.add<JsonObject>();
        o["key"] = k.key;
        o["title"] = k.title;
        o["level"] = notifyLevelName(k.level);
        o["tap"] = k.tap;
        o["group"] = k.group;
        o["groupTitle"] = k.groupTitle;
        o["name"] = k.name;
    }
}

std::vector<std::string> forPhone(const std::string& install, ShownById& shown, bool serverUp) {
    std::lock_guard<std::mutex> lock(mu);
    if (const auto before = onPhones.find(install); before != onPhones.end())
        for (const auto& [id, what] : before->second) shown.emplace(id, what);  // from an earlier connection
    const std::vector<ProblemChange> changes = tracker.forPhone(shown, serverUp);
    std::map<std::string, JsonDocument> byStart;  // a message is about one start of the hub (`boot`)
    for (const auto& c : changes) {
        const size_t dot = c.id.rfind('.');
        JsonDocument& d = byStart[c.id.substr(0, dot)];
        JsonObject o = d["changes"].add<JsonObject>();
        o["episode"] = std::strtoul(c.id.c_str() + dot + 1, nullptr, 10);
        o["type"] = changeTypeName(c.type);
        o["key"] = c.kind->key;
        o["title"] = c.kind->title;
        o["tap"] = c.kind->tap;
        o["level"] = notifyLevelName(c.kind->level);
        o["text"] = c.text;
        o["at"] = c.at;
        if (const uint32_t now = epoch(); c.at && now > c.at + kLateAfterS) o["late"] = timeOfDay(c.at);
    }
    std::vector<std::string> out;
    for (auto& [boot, d] : byStart) {
        d["t"] = "problems";
        d["boot"] = boot;
        serializeJson(d, out.emplace_back());
    }
    return out;
}

void sentToPhone(const std::string& install, const ShownById& shown) {
    if (install.empty()) return;
    std::lock_guard<std::mutex> lock(mu);
    ShownById& before = onPhones[install];
    for (const auto& [id, what] : shown)
        if (what.cleared) before[id] = what;  // it says `told` only of what's new
    for (auto it = before.begin(); it != before.end();)
        it = tracker.knows(it->first) ? std::next(it) : before.erase(it);
    if (before.empty()) onPhones.erase(install);
}

void told(const std::string& id, const std::string& install, const Shown& what) {
    if (install.empty()) return;
    std::lock_guard<std::mutex> lock(mu);
    if (tracker.knows(id)) onPhones[install][id] = what;
    if (toldQueue.size() < kMaxTold) toldQueue.push_back({id, install});
}

std::vector<Told> takeTold() {
    std::lock_guard<std::mutex> lock(mu);
    std::vector<Told> out;
    out.swap(toldQueue);
    return out;
}

bool handleCommand(const std::string& line) {
    std::lock_guard<std::mutex> lock(mu);
    if (line == "problems") {
        const auto a = tracker.active();
        console.printf("problems: %u active\n", unsigned(a.size()));
        for (const auto& p : a)
            console.printf("  %-18s %s, %s: %s\n", p.kind->key.c_str(), p.id.c_str(),
                           p.since ? timeOfDay(p.since).c_str() : "no time yet", p.text.c_str());
        return true;
    }
    if (line == "problem kinds") {
        for (const auto& k : tracker.kinds())
            console.printf("  %-18s %-14s %-8s tap %s\n", k.key.c_str(), notifyLevelName(k.level), k.title.c_str(),
                           k.tap.c_str());
        return true;
    }
    for (const char* verb : {"raise", "clear", "release"}) {
        const std::string prefix = std::string("problem ") + verb + " ";
        if (line.rfind(prefix, 0) != 0) continue;
        const std::string key = line.substr(prefix.size());
        const bool ok = std::strcmp(verb, "release") == 0 ? tracker.release(key)
                                                          : tracker.force(key, std::strcmp(verb, "raise") == 0);
        console.printf(ok ? "problem %s: %s (takes effect within 5 s)\n" : "problem: no \"%s\" (problem kinds)\n",
                       ok ? verb : key.c_str(), key.c_str());
        lastCheck = 0;  // check now
        return true;
    }
    return false;
}

}  // namespace hub::problems
