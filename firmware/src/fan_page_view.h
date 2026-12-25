#pragma once
#include <functional>
#include <optional>

#include "fan_page.h"
#include "ui.h"

#include <lvgl.h>

/// The roof fan's page (tap the fan tile): what it's doing and the inside temperature on the left; mode, speed,
/// air, lid, set temperature and timer on the right. What it says and what works is lib/core fan_page.h; a tap
/// goes to the fan's logic (roof_fan.h), whose answer shows at once. Screen task only.
namespace hub::fanpage {

void build(lv_obj_t* screen, std::function<void()> onBack);
void apply(const std::optional<fan::View>& v, Millis at, const Series& day, const Cell& inside, const ui::Status& s,
           Millis now);
void reset();  // forget what wasn't sent (leaving the page)

}  // namespace hub::fanpage
