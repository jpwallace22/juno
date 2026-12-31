#pragma once
#include <cstdint>
#include <string>

#include "forecast.h"

/// What the hub keeps to say when the battery will run out (docs/HUB.md, "Weather"): for now the forecast. Main loop only: it
/// writes flash.
namespace hub::insights {

void begin();
void weather(const Forecast& f, const char* from);  // a new one, from an app
uint32_t weatherGot();                              // when Apple gave the one it has, Unix seconds; 0: none
void poll();                                        // saves a new one, once nobody's press is under way
std::string describe();

}  // namespace hub::insights
