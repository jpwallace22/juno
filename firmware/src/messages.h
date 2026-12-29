#pragma once
#include <ArduinoJson.h>

#include <functional>
#include <string>

/// The JSON the hub sends about the van, shared by every link (the server uplink and the Bluetooth
/// link to Juno), so both say exactly the same thing (docs/MESSAGES.md, "Snapshot").
namespace hub::messages {

constexpr const char* kFirmware = "0.6.0";

/// Adds anything main knows to the health report (e.g. each device's Bluetooth signal).
using HealthExtras = std::function<void(JsonObject)>;
void setHealthContext(const char* resetReason, HealthExtras extras);

void buildSnapshot(JsonObject s);  // one object per card, each with its age in seconds
void buildHealth(JsonObject h);
/// The `day` message's body: the last 24 hours the screen's sparklines show, and today's lows and highs, for Juno to draw the same
/// (the hub's series, lows and highs; docs/MESSAGES.md). 48 half-hour points each, oldest first, null
/// where unknown: battery %, inside (the heater's unit), solar W, fridge °F, air (CO2 ppm).
void buildDay(JsonObject d);

// ---- Whole messages, the same on either link

std::string day();
std::string settings();
std::string problemKinds();
std::string ack(const std::string& id, bool ok, const std::string& why, const std::string& heaterJson,
                const std::string& fanJson);
/// "snap" or "beat". `keep`: a press moved on, so the server should save it now.
std::string snapshot(const char* type, bool keep = false);

}  // namespace hub::messages
