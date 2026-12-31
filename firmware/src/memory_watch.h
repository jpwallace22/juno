#pragma once
#include <string>

/// The hub's memory record (docs/HUB.md, "Seeing what happened"; lib/core memory_record.h): a sample every 15
/// minutes, logged and kept for 24 hours in the chip's restart-proof memory.
namespace hub::memwatch {

/// At boot, after log::begin(). `unplanned`: this boot follows a crash or watchdog; the samples taken
/// offline before it (whose log lines died with it) are logged again from the record.
void begin(bool unplanned);
void poll();  // call from loop(): a sample a minute after boot, then every 15 minutes; a warning, once, under the floor
std::string describe();  // console "memory": the last few samples

}  // namespace hub::memwatch
