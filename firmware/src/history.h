#pragma once
#include <string>

#include "sample.h"

/// Per-minute history for 7 days in PSRAM (lib/core: Sample, Ring, MinuteClock). Kept on the server too
/// (30 days): after a restart the uplink restores it from there (restoreOlder).
namespace hub::history {

/// The ring lives in PSRAM that startup leaves alone. `lastBootS`: the last boot's uptime (clock::
/// restoreAtBoot), or -1: with it the kept history carries on, shifted to before this boot; without it
/// (a power cut, a first boot) the ring starts empty.
bool begin(int64_t lastBootS);
void poll();   // call from loop()
size_t count();
bool at(size_t newestBack, Sample& out);  // 0 = newest
std::string describe(const Sample& s);
/// The fridge's 24-hour low and high (lib/core sample.h), recomputed each minute.
FridgeExtremes fridgeExtremes();
/// The screen's sparklines: the last 24 hours of battery, inside, solar and fridge, recomputed each minute.
Day day();
/// Goes up each time day() changes (each minute, and after a restore): who sends it knows to.
uint32_t dayVersion();
/// The oldest minute held, as minutes since boot; false if none.
bool oldest(int32_t& upMin);
/// Puts rows from before what's held (oldest first) ahead of it. Returns how many were added.
size_t restoreOlder(const Sample* older, size_t n);

}  // namespace hub::history
