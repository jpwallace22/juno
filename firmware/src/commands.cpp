#include "log.h"
#include "commands.h"

#include <deque>
#include <mutex>

#include "console.h"

namespace hub::commands {

namespace {
std::mutex mu;
struct Queued {
    std::string control, json;
};
std::deque<Queued> queue;
Status current;
}  // namespace

void submit(const std::string& heaterJson, const char* control) {
    std::lock_guard<std::mutex> lock(mu);
    current.pending = true;
    for (auto& q : queue)
        if (q.control == control) return void(q.json = heaterJson);  // replaces a waiting one: same count
    queue.push_back({control, heaterJson});
    current.submitted++;
}

void poll(const uplink::CommandHandler& run) {
    while (true) {
        std::string next;
        {
            std::lock_guard<std::mutex> lock(mu);
            if (queue.empty()) return;
            next = queue.front().json;
            queue.pop_front();
        }
        log::info("screen: heater %s", next.c_str());
        const uplink::CommandResult r = run(next, "");
        std::lock_guard<std::mutex> lock(mu);
        current.failed = !r.ok;
        current.why = r.why;
        current.pending = !queue.empty();
        current.finished++;
    }
}

Status status() {
    std::lock_guard<std::mutex> lock(mu);
    return current;
}

}  // namespace hub::commands
