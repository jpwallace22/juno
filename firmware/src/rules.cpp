#include "rules.h"

#include <Arduino.h>

#include <mutex>

#include "clock.h"
#include "console.h"
#include "ring.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

namespace hub::rules {

namespace {
constexpr Millis kEvaluateEvery = 5 * kSecond;

RulesEngine engine;
Ring<Event> queue;
std::mutex mu;
Millis lastEvaluate = 0;
}  // namespace

bool begin(const char* resetReason) {
    auto* storage = static_cast<Event*>(ps_malloc(kEventCapacity * sizeof(Event)));
    if (!storage) return false;
    queue.attach(storage, kEventCapacity);
    engine.setSink([](const Event& e) {
        {
            std::lock_guard<std::mutex> lock(mu);
            queue.push(e);
        }
        console.printf("event: %s\n", describe(e).c_str());
    });
    engine.restarted(resetReason, nowMs());
    return true;
}

void poll() {
    const Millis now = nowMs();
    if (now - lastEvaluate < kEvaluateEvery) return;
    lastEvaluate = now;
    VanState v;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        v = state;
    }
    engine.setPropaneTank(settings::tank());  // the hub's full mark, like every screen
    engine.evaluate(v, now);
}

size_t count() {
    std::lock_guard<std::mutex> lock(mu);
    return queue.count();
}

bool at(size_t back, Event& out) {
    std::lock_guard<std::mutex> lock(mu);
    return queue.at(back, out);
}

std::string describe(const Event& e) {
    char t[24];
    clock::format(clock::epochForUptime(e.upS), t, sizeof t);
    const char* level = e.level == Level::urgent ? "URGENT " : e.level == Level::warning ? "warning " : "";
    char buf[160];
    snprintf(buf, sizeof buf, "#%lu %s  %s%s", (unsigned long)e.id, t, level, e.text);
    return buf;
}

}  // namespace hub::rules
