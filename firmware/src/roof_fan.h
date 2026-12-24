#pragma once
#include <string>

#include "fan.h"
#include "uplink.h"

/// The roof fan (docs/internal/FAN-PLAN.md): hears its board's broadcasts, runs the fan's logic (lib/core fan.h) and
/// presses its buttons over Bluetooth. On a task of its own, so a heater command, which takes seconds, never
/// holds up a press or the timer. Does nothing while the `fan` setting is off. Thread-safe.
namespace hub::rooffan {

void begin();  // after settings and the clock: carries on from what was saved
/// A broadcast from the fan's address (the scan callback): its manufacturer data, company included.
void heard(const uint8_t* data, size_t n, int rssi);
/// Runs a command: the `fan` object as sent (docs/HUB.md §8.10). Answers at once; the fan gets there after.
uplink::CommandResult command(const std::string& json);
/// From the hub's own screen: the same, answered with what to show now.
fan::View ask(const fan::Request& q);
void stop();   // a firmware update is starting: lets go of the radio
std::string describe();
bool handleCommand(const std::string& line);  // the console's "fan ..."; false: not one

}  // namespace hub::rooffan
