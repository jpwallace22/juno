#pragma once
#include <cstdint>
#include <ArduinoJson.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core_time.h"

/// The hub's connection to the Juno server (docs/HUB.md, "Space Beam and the server"): one WebSocket, dialled out while
/// the hub is on the van Wi-Fi. Sends hello, then only the history and events the server lacks;
/// a heartbeat every 15 min; live snapshots every 5 s while Juno is watching. Commands from Juno
/// are handed to `onCommand` exactly as sent. The socket is the internet task's (internet.h); the rest is for any task.
namespace hub::uplink {

/// What a command did, or why it failed: the heater's state read back afterwards, or the fan's card at once.
struct CommandResult {
    bool ok = false;
    std::string why;         // e.g. "heater-not-responding"
    std::string heaterJson;  // {"state":1,"on":true,...} or empty
    std::string fanJson;     // the fan's card, for a fan command
};
/// One command: `heater` or `fan` is the object as sent, the other is empty.
struct Command {
    std::string id;    // as sent; empty: from here, and it's given one
    std::string from;  // for the log: "the server", "the phone"
    std::string heater, fan;
    Millis at = 0;                 // when it came in; 0: just now
    std::optional<Millis> made{};  // when it was made, by our clock; nothing from an older app
};
/// Runs a command without waiting for it: the fan's is answered at once, the heater's seconds later. `answered` is
/// called once for every command, from the main loop.
using Answered = std::function<void(const CommandResult&)>;
using CommandHandler = std::function<void(const Command&, const Answered& answered)>;

using HealthExtras = std::function<void(JsonObject)>;  // see messages.h

void begin(const char* resetReason, CommandHandler onCommand, HealthExtras extras);
void run(bool wifi);  // the internet task only: the socket, and everything sent. Without Wi-Fi it closes it
void poll();          // call from loop(): the commands and settings that came in
bool connected();
std::optional<int64_t> serverTime();  // now by the server's clock, Unix ms, once it's known
/// The hub screen's "Send test notification": asks the server to send one to every phone. False if
/// the server isn't connected.
bool requestTestNotification();
const char* bootId();        // random per boot (16 hex characters)
std::string newCommandId();  // for a command from the hub's own screen or console
uint32_t settingsVersion();  // the settings version the hub holds
bool live();                 // Juno is watching (snapshots every 5 s; visits more often)
std::string status();

}  // namespace hub::uplink
