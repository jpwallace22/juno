#pragma once
#include <mutex>

#include "van_state.h"

/// The hub's one VanState (lib/core/van_state.h), written by the scanner, GATT visits and the dish
/// reader. Always lock `stateMu`.
namespace hub {
extern std::mutex stateMu;
extern VanState state;
/// Someone is watching (a Juno client, Juno's live view through the server, or the hub's screen
/// awake): the battery and heater are held and read every 5 s (lib/core/modes.h).
bool watching();
}  // namespace hub
