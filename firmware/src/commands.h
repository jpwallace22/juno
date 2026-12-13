#pragma once
#include <string>

#include "uplink.h"

/// Heater commands from the hub's own screen. The screen task can't run them (a command takes
/// seconds on the heater's Bluetooth link), so it queues them here and the main loop runs them
/// through the same handler as Juno's commands (docs/HUB-FIRST.md §3.5). Thread-safe.
namespace hub::commands {

/// Queues a heater command: the `heater` object, e.g. {"on":true,"thermostat":true}.
void submit(const std::string& heaterJson);
/// Call from loop(): runs what's queued, one at a time.
void poll(const uplink::CommandHandler& run);

struct Status {
    bool pending = false;  // queued or running
    bool failed = false;   // the last one failed
    std::string why;       // why it failed
};
Status status();

}  // namespace hub::commands
