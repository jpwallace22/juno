#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "ui.h"

#include <lvgl.h>

/// The hub's own settings (the gear on the dashboard): notifications, how long the screen stays on, what counts as
/// level, and the hub itself. It's told everything and asks for everything through `Taps`. Screen task only.
namespace hub::settingspage {

struct Taps {
    std::function<void()> back, notifications;
    std::function<void(int minutes)> sleep;  // 0: never
    std::function<bool()> setLevel;          // false: the tilt sensor has no reading
};
struct Now {
    int sleepMin = 2;
    int notifyOff = 0;      // how many notifications are switched off
    bool levelSet = false;
    int64_t upS = 0;
    std::string wifi, firmware;
};
void build(lv_obj_t* screen, Taps taps);
void apply(const Now& n, const ui::Status& s);
void reset();  // leaving the page: "Tap to confirm" is off, a sleep time still being changed goes out

}  // namespace hub::settingspage
