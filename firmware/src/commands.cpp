#include "commands.h"

#include <deque>
#include <mutex>

#include "console.h"
#include "uptime.h"

namespace hub::commands {

namespace {
std::mutex mu;
struct Queued {
    std::string control, json;
    Millis at = 0;
};
std::deque<Queued> queue;
Status current;
bool running = false;  // handed on, not answered yet
}  // namespace

void submit(const std::string& heaterJson, const char* control) {
    std::lock_guard<std::mutex> lock(mu);
    current.pending = true;
    for (auto& q : queue)
        if (q.control == control)
            return void((q.json = heaterJson, q.at = nowMs()));  // replaces a waiting one: same count
    queue.push_back({control, heaterJson, nowMs()});
    current.submitted++;
}

void poll(const uplink::CommandHandler& run) {
    while (true) {
        Queued next;
        {
            std::lock_guard<std::mutex> lock(mu);
            if (running || queue.empty()) return;
            next = std::move(queue.front());
            queue.pop_front();
            running = true;
        }
        run({"", "the hub's screen", next.json, "", next.at}, [](const uplink::CommandResult& r) {
            std::lock_guard<std::mutex> lock(mu);
            running = false;
            current.failed = !r.ok;
            current.why = r.why;
            current.pending = !queue.empty();
            current.finished++;
        });
    }
}

Status status() {
    std::lock_guard<std::mutex> lock(mu);
    return current;
}

}  // namespace hub::commands
