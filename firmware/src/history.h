#pragma once
#include <string>

#include "sample.h"

/// Per-minute history for 7 days in PSRAM (lib/core: Sample, Ring, MinuteClock). Lost on reboot by design.
namespace hub::history {

bool begin();  // allocates the ring in PSRAM
void poll();   // call from loop()
size_t count();
bool at(size_t newestBack, Sample& out);  // 0 = newest
std::string describe(const Sample& s);
/// The fridge's 24-hour low and high (lib/core sample.h), recomputed each minute.
FridgeExtremes fridgeExtremes();
/// The screen's sparklines: the last 24 hours of battery, inside, solar and fridge, recomputed each minute.
Day day();

}  // namespace hub::history
