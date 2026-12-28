#pragma once
#include "radio_turns.h"

/// Turns with the Bluetooth radio (docs/HUB.md, "How the code is laid out"), taken to connect, to disconnect and to stop
/// the scan, and held no longer than that. A press goes first (radio_turns.h).
namespace hub::radio {

using For = RadioFor;

/// Waits its turn, and has the radio until it's destroyed. A task that already has it goes straight on.
class Turn {
public:
    explicit Turn(For what);
    ~Turn();
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;
};

}  // namespace hub::radio
