#pragma once
#include <NimBLEDevice.h>

#include <optional>

#include <cstdint>
#include <string>
#include <vector>

#include "redodo.h"
#include "velit.h"

/// Battery and heater over GATT: connect, read, disconnect ("visits", docs/HUB.md §5.3).
/// Blocking; call from one task only. The caller pauses scanning around each call.
namespace hub::gatt {

/// Print each connect/discover/write/reply step (console: "log gatt on|off").
extern bool stepLog;

struct Visit {
    bool ok = false;
    std::string text;  // one-line summary, or why it failed
    uint32_t ms = 0;   // connect to disconnect
    std::optional<juno::redodo::Reading> battery;
    std::optional<juno::velit::Status> heater;
    std::optional<juno::velit::Sensors> heaterSensors;
};

Visit battery(const NimBLEAddress& addr);
Visit heater(const NimBLEAddress& addr);
/// Sends `frame` to the heater exactly as given, then reads its status back.
Visit heaterCommand(const NimBLEAddress& addr, const std::vector<uint8_t>& frame);

}  // namespace hub::gatt
