#pragma once
#include <string>

#include "rules_engine.h"

/// Alert rules (lib/core: RulesEngine) feeding a 2,000-event queue in PSRAM that waits for the
/// next upload. Rules only inform; they never act on a device.
namespace hub::rules {

bool begin(const char* resetReason);  // queue in PSRAM; records "hub restarted"
void poll();                          // call from loop()
size_t count();
bool at(size_t newestBack, Event& out);  // 0 = newest
std::string describe(const Event& e);

}  // namespace hub::rules
