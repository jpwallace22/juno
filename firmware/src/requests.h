#pragma once
#include <optional>
#include <string>

#include "fan.h"
#include "heater_target.h"
#include "press_list.h"
#include "press_messages.h"
#include "uplink.h"

/// Every press, wherever it's from: the apps, the hub's screen or its console (docs/HUB.md, "Commands"). It changes what's
/// wanted of the device, goes on the list everyone sees, and the device's task carries it out. Never waits. Thread-safe.
namespace hub::requests {

/// Takes a press, or refuses it: the list says which, and how it ended. Returns its id.
std::string take(const uplink::Command& c);
/// From the hub's own screen: the `heater` object. What to show now comes with it.
struct Taken {
    std::string id;
    HeaterWant want;
};
Taken heater(const std::string& json);
fan::View fan(const fan::Request& q);
/// How a press went; nothing if it's no longer on the list.
std::optional<PressList::Press> how(const std::string& id);

void write(JsonObject o);  // the snapshot's `presses`
uint32_t version();        // goes up with every change to the list
void poll();               // main loop: a line in the log about each that ended
bool busy();               // a press for the heater is under way

// ---- For whoever drives the heater: the devices' task, or on the bench the mock

void heaterReady();  // it can take presses; until then they're refused
bool heaterWanted();
void heaterRead(const juno::velit::Status& s);
std::optional<HeaterTarget::Frame> heaterNext();
void heaterSent(uint8_t parts);
void heaterLost();  // it can't be reached: everything wanted of it has failed

void fanMoved();  // the fan's task: presses for it may have ended

}  // namespace hub::requests
