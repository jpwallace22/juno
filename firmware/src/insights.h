#pragma once
#include <cstdint>
#include <string>

#include "forecast.h"

/// When the battery will run out (docs/HUB.md, "When the battery runs out"): brings the forecast, the history and the models together, keeps what's
/// learned, and says it in the log. Main loop only: it writes flash.
namespace hub::insights {

void begin();
void weather(const Forecast& f, const char* from);      // a new one, from an app
void pastWeather(const Forecast& f, const char* from);  // days gone by, to measure the panels by
uint32_t weatherGot();                                  // when Apple gave the one it has, Unix seconds; 0: none
uint32_t weatherSince();  // it wants the days gone by from then on, Unix seconds; 0: it doesn't
void poll();              // a little each time: an hour to learn from, the minute's answer, or a save
std::string describe();

}  // namespace hub::insights
