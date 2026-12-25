#include "settings_page.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "theme.h"
#include "uptime.h"

namespace hub::settingspage {

namespace {
using namespace theme;
using ui::label;
using ui::text;

Taps taps;
Now last;
ui::StatusBar bar;
lv_obj_t *off, *sleepValue, *levelSub, *levelButton, *levelWord, *up, *wifi, *firmware;

constexpr int kM = size::screenMargin, kG = size::cardGap, kW = 800 - 2 * kM,
              kRowH = (480 - kG - ui::kTop - 3 * kG) / 4;
constexpr int kPad = 19, kNameX = kPad + 24 + 18;

std::string upFor(int64_t s) {
    const int64_t d = s / 86400;
    return d < 1 ? onFor(double(s)) : std::to_string(d) + (d == 1 ? " day" : " days");
}

// ---- Screen sleep: shows at once, saved on letting go

constexpr int kSleeps[] = {1, 2, 5, 10, 30, 0};  // minutes; 0: never
int picked = -1;                                 // where the - and + have got to; -1: not touched

int nearest(int minutes) {
    if (minutes == 0) return int(std::size(kSleeps)) - 1;
    int best = 0;
    for (int i = 1; i < int(std::size(kSleeps)) - 1; i++)
        if (std::abs(kSleeps[i] - minutes) < std::abs(kSleeps[best] - minutes)) best = i;
    return best;
}
std::string sleepText(int minutes) { return minutes ? std::to_string(minutes) + " min" : "Never"; }

void onSleepStep(int by, bool, bool) {
    if (picked < 0) picked = nearest(last.sleepMin);
    picked = std::clamp(picked + by, 0, int(std::size(kSleeps)) - 1);
    text(sleepValue, sleepText(kSleeps[picked]));
}
void saveSleep() {
    if (picked < 0) return;
    const int m = kSleeps[picked];
    picked = -1;
    if (m == last.sleepMin) return;
    last.sleepMin = m;
    if (taps.sleep) taps.sleep(m);
}

// ---- Level: it replaces the one before, so it takes a second tap

enum class Ask { idle, confirm, done, noReading } ask = Ask::idle;
Millis askUntil = 0;

void drawLevel() {
    const bool confirm = ask == Ask::confirm;
    text(levelWord, confirm                 ? "Tap to confirm"
                    : ask == Ask::done      ? "Set"
                    : ask == Ask::noReading ? "No reading"
                                            : "Set as level");
    ui::bgColour(levelButton, confirm ? ink() : cardEdge());
    ui::textColour(levelWord, confirm ? background() : ink());
    text(levelSub, !last.levelSet ? "Not set" : confirm ? "Replaces the one you set before" : "");
    ui::shown(levelSub, !last.levelSet || confirm);  // without it the name is centred
}
void asks(Ask a, Millis forMs) {
    ask = a, askUntil = nowMs() + forMs;
    drawLevel();
}
void onLevel(lv_event_t*) {
    if (ask != Ask::confirm) return asks(Ask::confirm, 5 * kSecond);
    const bool ok = taps.setLevel && taps.setLevel();
    if (ok) last.levelSet = true;
    asks(ok ? Ask::done : Ask::noReading, 3 * kSecond);
}

// ---- Building

/// A row's card: its icon and name, and a line under it (`sub`).
lv_obj_t* rowCard(lv_obj_t* scr, int row, const char* glyph, const char* name, lv_obj_t** sub = nullptr) {
    lv_obj_t* c = ui::panel(scr, kM, ui::kTop + row * (kRowH + kG), kW, kRowH);
    if (glyph) {
        lv_obj_align(label(c, font::iconMedium(), muted(), glyph), LV_ALIGN_LEFT_MID, kPad, 0);
    } else {
        lv_obj_t* spot = ui::plain(c);
        lv_obj_set_size(spot, 24, 24);
        lv_obj_align(spot, LV_ALIGN_LEFT_MID, kPad, 0);
        ui::vial(spot, 24);
    }
    lv_obj_t* group = ui::plain(c);
    lv_obj_set_size(group, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
    label(group, font::heading(), ink(), name);
    if (sub) *sub = label(group, font::detail(), muted());
    lv_obj_align(group, LV_ALIGN_LEFT_MID, kNameX, 0);
    return c;
}

lv_obj_t* fill(lv_obj_t* parent, int w, int h, int radius) {
    lv_obj_t* b = ui::rect(parent, 0, 0, w, h, cardEdge(), radius);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
    ui::pressable(b);
    return b;
}
}  // namespace

void build(lv_obj_t* scr, Taps t) {
    taps = std::move(t);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Settings", ink(), [](lv_event_t*) {
        if (taps.back) taps.back();
    });

    lv_obj_t* n = rowCard(scr, 0, icon::notifications, "Notifications");
    lv_obj_add_flag(n, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(n, cardEdge(), LV_STATE_PRESSED);  // as the dashboard's cards
    lv_obj_add_event_cb(
        n,
        [](lv_event_t*) {
            if (taps.notifications) taps.notifications();
        },
        LV_EVENT_CLICKED, nullptr);
    lv_obj_align(label(n, font::iconMedium(), muted(), icon::forward), LV_ALIGN_RIGHT_MID, -kPad, 0);
    off = label(n, font::body(), muted());
    lv_obj_align(off, LV_ALIGN_RIGHT_MID, -kPad - 36, 0);

    constexpr int key = size::touchTarget, valueW = 120;
    lv_obj_t* z = rowCard(scr, 1, icon::sleep, "Screen sleep");
    for (int side : {-1, 1}) {
        lv_obj_t* b = fill(z, key, key, LV_RADIUS_CIRCLE);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, side > 0 ? -kPad : -kPad - key - valueW, 0);
        ui::stepButton(b, Hold::Kind::degrees, side, onSleepStep);
        for (lv_event_code_t c :
             {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})  // after stepButton's own: the tap's step is in
            lv_obj_add_event_cb(b, [](lv_event_t*) { saveSleep(); }, c, nullptr);
        lv_obj_center(label(b, font::iconLarge(), ink(), side < 0 ? icon::minus : icon::plus));
    }
    sleepValue = label(z, font::heading(), ink());
    lv_obj_set_width(sleepValue, valueW);
    lv_obj_set_style_text_align(sleepValue, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(sleepValue, LV_ALIGN_RIGHT_MID, -kPad - key, 0);

    lv_obj_t* l = rowCard(scr, 2, nullptr, "Level", &levelSub);
    levelButton = fill(l, 180, key, size::cardRadius);
    lv_obj_align(levelButton, LV_ALIGN_RIGHT_MID, -kPad, 0);
    lv_obj_add_event_cb(levelButton, onLevel, LV_EVENT_CLICKED, nullptr);
    levelWord = label(levelButton, font::body(), ink());
    lv_obj_center(levelWord);

    lv_obj_t* h = rowCard(scr, 3, icon::hub, "Hub", &up);
    firmware = label(h, font::body(), muted());
    lv_obj_align(firmware, LV_ALIGN_RIGHT_MID, -kPad, 0);
    wifi = label(h, font::body(), muted());
    lv_obj_align(wifi, LV_ALIGN_RIGHT_MID, -kPad - 160, 0);
    drawLevel();
}

void apply(const Now& n, const ui::Status& s) {
    last = n;
    bar.apply(s);
    text(off, n.notifyOff ? std::to_string(n.notifyOff) + " off" : "All on");
    if (picked < 0) text(sleepValue, sleepText(n.sleepMin));
    if (ask != Ask::idle && nowMs() >= askUntil) ask = Ask::idle;
    drawLevel();
    text(up, "Up " + upFor(n.upS));
    text(wifi, n.wifi.empty() ? "No Wi-Fi" : "Wi-Fi " + n.wifi);
    text(firmware, "Firmware " + n.firmware);
}

void reset() {
    ui::letGo();
    saveSleep();
    ask = Ask::idle;
}

}  // namespace hub::settingspage
