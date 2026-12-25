#pragma once
#include <string>

#include "uplink.h"

/// Bench build only: plausible van readings for every device, drifting a little, so the screen and
/// the server have data to show. Not a simulator, and not a feature (docs/HUB.md, "Updates").
namespace hub::mock {

void poll();  // call from loop(): refreshes every device's reading every 5 s
/// A heater command (same JSON as from Juno) applied to the mock heater at once.
uplink::CommandResult heater(const std::string& json);
std::string describe();  // one line for the report

}  // namespace hub::mock
