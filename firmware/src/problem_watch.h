#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <ArduinoJson.h>

#include "problems.h"

/// Runs the problem catalogue (lib/core problems, problem_catalog) on the hub: checks every 5 s, logs each
/// change, keeps what's wrong in flash, and says what the server and Juno still have to hear of it
/// (docs/NOTIFICATIONS.md). Thread-safe.
namespace hub::problems {

void begin(const char* resetReason, const char* crash = "");  // crash: crashreport::begin
void poll();                                                  // call from loop(): it writes flash

// ---- For the server (`problemsNow`)

uint32_t version();            // goes up when the list has something new to say
void list(JsonObject out);     // what's on, what's over and what happened
void sent();                   // the list went out
void had(JsonArrayConst ids);  // the server has these, which are over

// ---- For a phone in range (the Bluetooth backup)

/// The messages a phone needs now, if any: what's wrong that the server hasn't heard of, and what's over. `shown` is what it's
/// been given on this connection.
std::vector<std::string> forPhone(const std::string& install, ShownById& shown, bool serverUp);
/// Those messages have gone to it, so it isn't given them again on its next connection.
void sentToPhone(const std::string& install, const ShownById& shown);

/// The phone showed this problem itself: the server is told, so it won't push the same one to that phone when Starlink
/// returns.
struct Told {
    std::string id, install;
};
void told(const std::string& id, const std::string& install, const Shown& what);
std::vector<Told> takeTold();  // and forgets them (the uplink sends them)

/// Console (testing on demand): "problems" lists the active ones; "problem raise|clear|release <key>";
/// "problem kinds" lists the catalogue. Returns false if it isn't a problem command.
bool handleCommand(const std::string& line);

/// The catalogue as the hub screen's notification page lists it.
struct Entry {
    std::string key, group, groupTitle, name;
};
std::vector<Entry> entries();

/// The catalogue, for the notification switches (Juno, the hub screen): each kind's key, title, level, tap
/// target, and its place in the settings (group, groupTitle, name).
void catalogue(JsonArray out);

}  // namespace hub::problems
