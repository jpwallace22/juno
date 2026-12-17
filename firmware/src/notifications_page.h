#pragma once
#include <functional>

#include "ui.h"

#include <lvgl.h>

/// The hub screen's notification settings (approved mockup; the bell on the dashboard): the devices on the
/// left, the selected device's switches on the right, "Send test notification" below. Built from the hub's
/// catalogue, so a notification added there appears here. Switches edit the hub's settings, the same ones
/// Juno edits. Screen task only.
namespace hub::notifypage {

void build(lv_obj_t* screen, std::function<void()> onBack);
void apply(const ui::Status& s);  // reads the catalogue and the settings; touches only what changed

}  // namespace hub::notifypage
