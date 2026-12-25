#pragma once
#include <cstdint>
#include <string>

/// The new hub's 7″ screen (Waveshare build): the van at a glance, refreshed every second. Read-only
/// for now (docs/HUB-FIRST.md §5, phase 0). Three layers:
///   display.cpp          the panel, LVGL and the screen task (the only code that touches LVGL)
///   dashboard_page.cpp   the layout: builds the widgets, applies a view model, redraws what changed
///   lib/core/dashboard   the view model: what each tile says and its tone, from the state store
///                        (plain C++, tested natively)
/// A new page is a page file plus, if it shows new data, a view model in lib/core.
namespace hub::screen {

bool begin();  // false if the panel failed
/// Stops the panel until the next boot (before an update writes flash, and at restart).
void stop();
std::string describe();             // console "screen": draw time, bytes copied, stack and pool use
/// Backlight on. It goes off after a while without a touch (a setting, 2 minutes); a touch wakes it. While awake, the
/// screen counts as someone watching (docs/HUB-FIRST.md §2).
bool isAwake();
void sleepNow();                    // console "idle": backlight off now
void setTouchLog(bool on);          // console "touch log on|off": print where each touch lands
void finger(int x, int y, uint32_t ms); // console "touch hold": as a finger held there would
void resetStats();                  // console "screen reset"
void stress(uint32_t seconds);      // console "screen stress <s>": redraw everything every 100 ms
bool page(const std::string& name); // console "screen page <dashboard|heater|fan|level|settings|notifications>": as a tap would (false: no such page)

}  // namespace hub::screen
