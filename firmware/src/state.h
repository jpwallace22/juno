#pragma once
#include <mutex>

#include "van_state.h"

/// The hub's one VanState (lib/core/van_state.h), written by the scanner, GATT visits and the dish
/// reader. Always lock `stateMu`.
namespace hub {
extern std::mutex stateMu;
extern VanState state;
}  // namespace hub
