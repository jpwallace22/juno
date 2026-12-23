#include "problem_watch.h"

#include <Arduino.h>

#include <cstring>
#include <mutex>

#include "clock.h"
#include "console.h"
#include "history.h"
#include "log.h"
#include "problem_catalog.h"
#include "ring.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

namespace hub::problems {

namespace {
constexpr Millis kCheckEvery = 5 * kSecond;
constexpr size_t kCapacity = 500;

ProblemTracker tracker;
Ring<Queued> queue;
std::mutex mu;  // the tracker and the queue
uint32_t nextId = 1;
Millis lastCheck = 0;

void copy(char* to, size_t n, const std::string& from) {
    std::strncpy(to, from.c_str(), n - 1);
    to[n - 1] = 0;
}

void record(const ProblemChange& c) {
    Queued q{};
    q.id = nextId++;
    q.upS = uint32_t(c.at / kSecond);
    q.episode = c.episode;
    q.type = uint8_t(c.type);
    q.level = uint8_t(c.kind->level);
    copy(q.key, sizeof q.key, c.kind->key);
    copy(q.title, sizeof q.title, c.kind->title);
    copy(q.tap, sizeof q.tap, c.kind->tap);
    copy(q.text, sizeof q.text, c.text);
    queue.push(q);
}
}  // namespace

bool begin(const char* resetReason, const char* crash) {
    auto* storage = static_cast<Queued*>(ps_malloc(kCapacity * sizeof(Queued)));
    if (!storage) return false;
    std::lock_guard<std::mutex> lock(mu);
    queue.attach(storage, kCapacity);
    addProblemCatalog(tracker, resetReason, crash, settings::fan());
    return true;
}

void poll() {
    const Millis now = nowMs();
    if (lastCheck && now - lastCheck < kCheckEvery) return;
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
        if (!queue.ready()) return;
        changes = tracker.update({v, now, settings::tank(), h});
        for (const auto& c : changes) record(c);
    }
    for (const auto& c : changes)
        log::info("problem %s: %s (%s, episode %lu)", changeTypeName(c.type), c.text.c_str(), c.kind->key.c_str(),
                  (unsigned long)c.episode);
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

namespace {
std::vector<Told> toldQueue;  // under mu
constexpr size_t kMaxTold = 200;
}

void toJson(const Queued& q, JsonObject c) {
    c["id"] = q.id;
    c["episode"] = q.episode;
    c["type"] = changeTypeName(ProblemChange::Type(q.type));
    c["key"] = q.key;
    c["title"] = q.title;
    c["tap"] = q.tap;
    c["level"] = notifyLevelName(NotifyLevel(q.level));
    c["text"] = q.text;
    const uint32_t at = clock::epochForUptime(q.upS);
    c["at"] = at;
    constexpr uint32_t kLateAfterS = 10 * 60;
    if (at && uint32_t(nowMs() / kSecond) - q.upS > kLateAfterS) {
        char t[16];
        const time_t tt = at;
        struct tm lt;
        localtime_r(&tt, &lt);
        strftime(t, sizeof t, "%l:%M %p", &lt);
        c["late"] = t[0] == ' ' ? t + 1 : t;
    }
}

void told(uint32_t episode, const std::string& install) {
    if (install.empty()) return;
    std::lock_guard<std::mutex> lock(mu);
    if (toldQueue.size() < kMaxTold) toldQueue.push_back({episode, install});
}

std::vector<Told> takeTold() {
    std::lock_guard<std::mutex> lock(mu);
    std::vector<Told> out;
    out.swap(toldQueue);
    return out;
}

size_t count() {
    std::lock_guard<std::mutex> lock(mu);
    return queue.count();
}

bool at(size_t back, Queued& out) {
    std::lock_guard<std::mutex> lock(mu);
    return queue.at(back, out);
}

bool handleCommand(const std::string& line) {
    std::lock_guard<std::mutex> lock(mu);
    if (line == "problems") {
        const auto a = tracker.active();
        console.printf("problems: %u active\n", unsigned(a.size()));
        for (const auto& p : a)
            console.printf("  %-18s episode %lu, %lu min: %s\n", p.kind->key.c_str(), (unsigned long)p.episode,
                           (unsigned long)((nowMs() - p.since) / kMinute), p.text.c_str());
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
