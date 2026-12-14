#pragma once
#include <functional>
#include <string>

#include "dashboard.h"

#include <lvgl.h>

/// The screen's one page: the agreed layout (battery and inside temperature biggest on the left, six
/// tiles on the right, a status bar on top). Builds the widgets once, then applies a Dashboard view
/// model, touching only what changed. Runs on the screen task only.
namespace hub::page {

struct StatusBar {
    std::string clock;  // empty: no clock yet
    std::string link;   // "Wi-Fi   server connected"
};

void build(lv_obj_t* screen, std::function<void()> onHeaterTap);
void apply(const Dashboard& d, const StatusBar& s);

}  // namespace hub::page
