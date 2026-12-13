#include "commands.h"

#include <deque>
#include <mutex>

#include "console.h"

namespace hub::commands {

namespace {
std::mutex mu;
std::deque<std::string> queue;
Status current;
}  // namespace

void submit(const std::string& heaterJson) {
    std::lock_guard<std::mutex> lock(mu);
    queue.push_back(heaterJson);
    current.pending = true;
    current.submitted++;
}

void poll(const uplink::CommandHandler& run) {
    while (true) {
        std::string next;
        {
            std::lock_guard<std::mutex> lock(mu);
            if (queue.empty()) return;
            next = queue.front();
            queue.pop_front();
        }
        console.printf("screen: heater %s\n", next.c_str());
        const uplink::CommandResult r = run(next);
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
