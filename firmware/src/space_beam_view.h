#pragma once
#include <functional>

#include "space_beam_page.h"
#include "ui.h"

#include <lvgl.h>

/// Space Beam's page (tap its card): its state and the connection on the left; the data used this month, power and
/// dropouts on the right. What it says is lib/core space_beam_page.h. It controls nothing. Screen task only.
namespace hub::beampage {

void build(lv_obj_t* screen, std::function<void()> onBack);
void apply(const SpaceBeamPage& p, const ui::Status& s);

}  // namespace hub::beampage
