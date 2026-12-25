#pragma once
#include <string>

#include "uplink.h"

/// Heater commands from the hub's own screen. The screen task can't run them (a command takes
/// seconds on the heater's Bluetooth link), so it queues them here and the main loop runs them
/// through the same handler as Juno's commands (docs/MESSAGES.md, "Commands"). Thread-safe.
namespace hub::commands {

/// Queues a heater command: the `heater` object, e.g. {"on":true,"thermostat":true}. `control` names
/// what it sets ("power", "mode", "temp", "gear"): the last tap wins, so a command for the same control
/// still waiting in the queue is replaced, not followed (tapping Manual, Thermostat, Manual sends one).
void submit(const std::string& heaterJson, const char* control);
/// Call from loop(): runs what's queued, one at a time.
void poll(const uplink::CommandHandler& run);

struct Status {
    bool pending = false;     // queued or running
    bool failed = false;      // the last one failed
    std::string why;          // why it failed
    uint32_t submitted = 0;   // counts: when finished == submitted, every command has an outcome
    uint32_t finished = 0;    //   (and the heater's state read back is in the state store)
};
Status status();

}  // namespace hub::commands
