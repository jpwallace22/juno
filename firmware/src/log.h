#pragma once
#include <cstddef>
#include <cstdint>

/// The hub's log: lines worth keeping (connections, visits that fail, commands, restarts, updates,
/// warnings). Each goes to the console as before and into a queue in PSRAM that the uplink sends to
/// the server, which keeps 14 days (`task logs`). The 10-second report and console replies stay
/// console-only. Thread-safe.
namespace hub::log {

enum class Level : uint8_t { info, warn, error };

struct Line {
    uint32_t id;   // per boot, from 1
    uint32_t upS;  // uptime when logged (the uplink turns it into a time)
    Level level;
    char text[150];
};

bool begin();  // allocates the queue in PSRAM; lines before it go to the console only
void info(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void warn(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void error(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

size_t count();
bool at(size_t newestBack, Line& out);  // 0 = newest
const char* levelName(Level l);

}  // namespace hub::log
