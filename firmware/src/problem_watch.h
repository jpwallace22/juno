#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <ArduinoJson.h>

/// Runs the problem catalogue (lib/core problems, problem_catalog) on the hub: checks every 5 s, logs each
/// change, and queues it (PSRAM) for the server and Juno to deliver as notifications
/// (docs/NOTIFICATIONS-PLAN.md). Thread-safe.
namespace hub::problems {

bool begin(const char* resetReason);
void poll();  // call from loop()

/// One change waiting to be sent: the queue keeps everything a notification needs, so senders know no
/// problem by name.
struct Queued {
    uint32_t id;       // per boot, from 1
    uint32_t upS;      // when (uptime; senders turn it into a time)
    uint32_t episode;  // with the boot id: one start-to-clear
    uint8_t type;      // ProblemChange::Type
    uint8_t level;     // NotifyLevel
    char key[24], title[24], tap[16];
    char text[96];
};
size_t count();
bool at(size_t newestBack, Queued& out);  // 0 = newest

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
