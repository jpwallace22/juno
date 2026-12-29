#pragma once
#include <ArduinoJson.h>

#include <cstdint>
#include <optional>

#include "core_time.h"
#include "heater_target.h"
#include "press_list.h"

/// Presses for the heater, and how they went, as the apps and the server send and get them (docs/MESSAGES.md).
namespace hub {

/// A command's `heater` object. `on: true` alone starts it in thermostat mode.
HeaterWant readHeaterCommand(JsonVariantConst o);
/// The snapshot's `want`.
void write(JsonObject o, const HeaterWant& w);
/// The snapshot's `presses`. `at`: now by the server's clock, Unix ms, if it's known.
void write(JsonObject o, const PressList& l, Millis now, std::optional<int64_t> at);

}  // namespace hub
