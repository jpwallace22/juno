#pragma once
#include <cstdint>
#include <optional>
#include <set>
#include <string>

#include "dashboard.h"

/// The hub's settings (lib/core/hub_settings): kept in flash, applied on the hub, versioned. Edited by
/// Juno over Bluetooth or the console, and combined with the server's copy (docs/MESSAGES.md, "Two copies of the settings").
/// Thread-safe.
namespace hub::settings {

void begin();  // loads from flash and applies
void poll();   // call from loop(): saves what changed, and dates the edits made before the hub knew the time
/// The server's copy (a `settings` message). `timed`: it keeps the times, so the two are combined (hub_settings.h); if not,
/// a newer one replaces ours. True if ours changed.
bool fromServer(const std::string& json, bool timed);
/// An edit, from any task: the fields given replace ours, the version goes up, and poll() saves it. `by` is for the console log.
bool edit(const std::string& json, const char* by);

uint32_t version();
std::string json();  // the whole object, with `v`
PropaneTank tank();  // with the full mark, if set
std::string propaneSensor();
bool keep();                  // keep the history, log and clock through a restart (the "keep" switch)
int screenSleepMin();         // minutes without a touch before the screen goes dark; 0: never
std::optional<Tilt> level();  // the tilt sensor's level ("tilt zero"), if set
/// Notifications switched off, by key (the `notify` map; absent or true: on).
std::set<std::string> notifyOff();
/// Switches one notification on or off. `by`: for the log.
void setNotify(const std::string& key, bool on, const char* by);

}  // namespace hub::settings
