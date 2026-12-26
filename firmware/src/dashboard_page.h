#pragma once
#include <functional>

#include "dashboard.h"
#include "ui.h"

#include <lvgl.h>

/// The hub screen's first page: the van at a glance (docs/DESIGN.md). Inside is the biggest thing on it, over the
/// battery; beside them six cards: the heater and the fan, solar, the fridge, propane and Space Beam. build() makes it
/// once, apply() puts the view model in it. Screen task only.
namespace hub::page {

struct Taps {
    std::function<void()> heater, fan, settings, level, spaceBeam;
};
void build(lv_obj_t* screen, Taps taps);
void apply(const Dashboard& d, const ui::Status& s);

}  // namespace hub::page
