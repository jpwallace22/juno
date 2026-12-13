#pragma once
#include <ArduinoJson.h>

#include <functional>

/// The JSON the hub sends about the van, shared by every link (the server uplink and the Bluetooth
/// link to Juno), so both say exactly the same thing (docs/HUB.md §8.5–8.6).
namespace hub::messages {

constexpr const char* kFirmware = "0.6.0";

/// Adds anything main knows to the health report (e.g. each device's Bluetooth signal).
using HealthExtras = std::function<void(JsonObject)>;
void setHealthContext(const char* resetReason, HealthExtras extras);

void buildSnapshot(JsonObject s);  // one object per card, each with its age in seconds
void buildHealth(JsonObject h);

}  // namespace hub::messages
