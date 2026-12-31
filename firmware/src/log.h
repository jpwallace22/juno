#pragma once
#include <cstddef>
#include <cstdint>

/// The hub's log: lines worth keeping (connections, visits that fail, commands, restarts, updates,
/// warnings). Each goes to the console as before and into a queue in PSRAM that the uplink sends to
/// the server, which keeps them far longer (`task logs`). The 10-second report and console replies stay
/// console-only. Thread-safe.
namespace hub::log {

enum class Level : uint8_t { info, warn, error };

struct Line {
    uint32_t id;  // per boot, from 1
    int32_t upS;  // uptime when logged (the uplink turns it into a time); negative: before this boot
    Level level;
    char text[150];
};

/// The queue lives in PSRAM that startup leaves alone. `lastBootS`: the last boot's uptime (clock::
/// restoreAtBoot), or -1. With it, lines the server never got carry on into this boot (renumbered, their
/// times shifted to before it); lines it already has are dropped. Lines before begin() go to the console only.
bool begin(int64_t lastBootS);
/// How many lines were pushed out before the server got them, when it has them up to `upTo`. Told once.
uint32_t lost(uint32_t upTo);
/// The server has every line up to `id` (this boot's numbering): those needn't survive a restart.
void sent(uint32_t id);
void info(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void warn(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void error(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

size_t count();
bool at(size_t newestBack, Line& out);  // 0 = newest
const char* levelName(Level l);

}  // namespace hub::log
