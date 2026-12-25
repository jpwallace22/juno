#pragma once
#include <functional>

#include "leveling.h"
#include "ui.h"

#include <lvgl.h>

/// The Level page (the level icon in the dashboard's top bar): the van leaning from the side and from the front, and
/// from above with the blocks each tire needs. All green once it's level. Screen task only.
namespace hub::levelpage {

void build(lv_obj_t* screen, std::function<void()> onBack);
void apply(const LevelPage& p, const ui::Status& s);

}  // namespace hub::levelpage
