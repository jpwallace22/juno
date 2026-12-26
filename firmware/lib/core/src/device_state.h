#pragma once
#include <optional>
#include <string>

#include "fan.h"
#include "starlink.h"
#include "velit.h"

/// The heater, the fan or Space Beam in words, and how it looks: the hub's screens (docs/DESIGN.md). The same words and looks as
/// the phone's (JunoKit DeviceState), tested against the same cases (test/fixtures/device_states.json); only the small
/// line differs in places, and the cases say where.
namespace hub {

struct DeviceState {
    enum class Look {
        unknown,  // never heard
        off,
        waiting,  // on or on its way, and not running
        running,  // the only one in solid colour; Space Beam: online
    };
    Look look = Look::unknown;
    std::string word = "–";
    std::string line;         // what it's set to: "to 70°", "Auto 72°", "Manual"
    std::string note;         // smaller: "Thermostat", "8 W", "Lid closed"; or the problem
    int bar = 0, barOf = 10;  // the fan's speed or, in Manual, the heater's level; 0: no bar
    bool fault = false;       // `note` is a problem: the device's own fault, or why a command didn't happen
};

/// `starting`: a power tap the heater hasn't confirmed (true on, false off). `problem`: the hub's warning, or why a
/// command didn't happen.
DeviceState heaterState(const juno::velit::Status& s, std::optional<bool> starting = std::nullopt,
                        const std::string& problem = "");
DeviceState fanState(const fan::View& v);
/// Solid only when it's online: on but with no internet looks like waiting. No reading: Offline if it's `lost`.
DeviceState spaceBeamState(const std::optional<juno::starlink::Summary>& s, bool lost, const std::string& problem = "");

}  // namespace hub
