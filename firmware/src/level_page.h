#pragma once
#include <functional>

#include "leveling.h"
#include "ui.h"

#include <lvgl.h>

/// The Level page (the level icon in the dashboard's top bar; approved mockup 2026-12-20): the lean in
/// degrees and the blocks it needs on the left, the van from above with the bubble and each tire's
/// stack on the right. Screen task only.
namespace hub::levelpage {

void build(lv_obj_t* screen, std::function<void()> onBack);
void apply(const LevelPage& p, const ui::Status& s);

}  // namespace hub::levelpage
