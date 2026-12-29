#pragma once
#include <string>

#include "fan.h"
#include "uplink.h"

/// The roof fan (docs/HUB.md, "Roof fan"): hears its board's broadcasts, runs the fan's logic (lib/core fan.h) and
/// presses its buttons over Bluetooth. On a task of its own, so a heater command, which takes seconds, never
/// holds up a press or the timer. Thread-safe.
namespace hub::rooffan {

void begin();  // after settings and the clock: carries on from what was saved
/// A broadcast from the fan's address (the scan callback): its manufacturer data, company included.
void heard(const uint8_t* data, size_t n, int rssi);
/// What became of a command. `parts`, `over`: for the list of presses (press_list.h).
struct Asked {
    std::string why;  // it can't be done; empty: accepted
    uint8_t parts = 0, over = 0;
    bool already = false;  // it was so: nothing to wait for
};
/// Runs a command (`id`: as the log shows it): the `fan` object as sent (docs/MESSAGES.md, "Commands"). Answers at once; the fan gets there after.
/// `at`: when it came in. For requests.cpp alone: every press goes through there.
Asked command(const std::string& id, const std::string& json, Millis at);
fan::View now();
void stop();  // a firmware update is starting: lets go of the radio
std::string describe();
bool handleCommand(const std::string& line);  // the console's "fan ..."; false: not one

}  // namespace hub::rooffan
