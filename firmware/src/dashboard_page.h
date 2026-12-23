#pragma once
#include <functional>

#include "dashboard.h"
#include "ui.h"

#include <lvgl.h>

/// The dashboard (docs/DESIGN.md; approved mockup): battery and inside temperature biggest on the
/// left, six cards on the right, the status bar on top. Builds the widgets once, then applies a
/// Dashboard view model, touching only what changed. Screen task only.
namespace hub::page {

void build(lv_obj_t* screen, std::function<void()> onHeaterTap, std::function<void()> onBellTap,
           std::function<void()> onLevelTap, std::function<void()> onFanTap);
void apply(const Dashboard& d, const ui::Status& s);

}  // namespace hub::page
