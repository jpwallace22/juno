#pragma once
#include <functional>

#include "core_time.h"
#include "commands.h"
#include "dashboard.h"
#include "ui.h"

#include <lvgl.h>

/// The heater page (tap the heater tile): its state and the inside temperature on the
/// left; On/Off, Thermostat/Manual, and the set temperature (Thermostat) or level (Manual) on the
/// right. Commands go to the main loop through hub::commands, exactly as chosen (no limits). Screen
/// task only.
namespace hub::heaterpage {

void build(lv_obj_t* screen, std::function<void()> onBack);
/// `commands` must be read before the state `p` was made from: then a finished command's read-back
/// is already in `p`.
void apply(const HeaterPage& p, const ui::Status& s, const commands::Status& commands, Millis now);
void reset();  // leaving the page: a temperature still waiting for more presses goes out now

}  // namespace hub::heaterpage
