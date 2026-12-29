#include "radio.h"

#include <Arduino.h>

#include <condition_variable>
#include <mutex>

#include "longest_waits.h"
#include "uptime.h"

namespace hub::radio {

namespace {
std::mutex mu;  // everything below
std::condition_variable freed;
RadioTurns turns;
TaskHandle_t holder = nullptr;
int depth = 0;  // turns within the holder's turn, itself included
For holdingFor = For::test;
Millis since = 0;
}  // namespace

Turn::Turn(For what) {
    const TaskHandle_t me = xTaskGetCurrentTaskHandle();
    const Millis asked = nowMs();
    std::unique_lock<std::mutex> lock(mu);
    if (holder == me) {
        depth++;
        return;
    }
    const RadioTurns::Ticket ticket = turns.ask(what);
    freed.wait(lock, [&] { return turns.take(ticket); });
    holder = me, depth = 1, holdingFor = what, since = nowMs();
    using Kind = LongestWaits::Kind;
    if (what != For::test) longestWaits.add(what == For::press ? Kind::radioPress : Kind::radioReading, since - asked);
}

Turn::~Turn() {
    std::lock_guard<std::mutex> lock(mu);
    if (--depth) return;
    if (holdingFor != For::test) longestWaits.add(LongestWaits::Kind::turn, nowMs() - since);
    holder = nullptr;
    turns.done();
    freed.notify_all();
}

}  // namespace hub::radio
