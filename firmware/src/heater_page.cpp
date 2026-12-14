#ifdef HUB_BOARD_WAVESHARE
#include "heater_page.h"

#include <lvgl.h>

#include <cstdio>
#include <cstring>

#include "commands.h"
#include "theme.h"

LV_FONT_DECLARE(font_big);

namespace hub::heaterpage {

namespace {
// Juno's dark theme (theme.h, from Juno/Theme.swift). Buttons are cards with an outline, like the
// app's "Turn off"; "Turn on" and the chosen mode and gear are filled with the heater's colour.
const lv_color_t kBg = theme::background(), kTile = theme::card(), kButton = theme::card(), kText = theme::ink(),
                 kDim = theme::muted(), kDetail = theme::muted(), kEdge = theme::cardEdge(), kBad = theme::rust(),
                 kApricot = theme::apricot(), kOnApricot = theme::ink();

// Temperature presses wait this long for another before going out as one command.
constexpr Millis kTempSettle = 1500;

std::function<void()> back;
HeaterPage last;  // the heater as last read: the controls act on it
lv_obj_t *insideValue, *stateLabel, *supplyLabel, *note;
lv_obj_t *power, *powerLabel, *thermoBtn, *manualBtn, *tempRow, *tempLabel, *gearRow, *gears[5];

// Optimistic UI: a tap shows its result at once. When every command the page sent has finished, the
// heater's state read back decides: what it shows stays, anything it doesn't rolls back at once (with
// the hub's reason, or "no change"). kExpectFor is only a last resort if a command never finishes.
constexpr Millis kExpectFor = 30 * kSecond;
std::string rollbackNote;
struct Expected {
    bool on = false, onSet = false;
    bool thermostat = false, thermostatSet = false;
    int gear = 0;
    bool gearSet = false;
    int temp = 0;
    bool tempSet = false, tempSent = false;
    uint32_t at = 0, tempPressedAt = 0;
} expect;

// Same frame as the dashboard (dashboard_page.cpp): the hero card on the left, the 2×3 tile grid on the
// right, so moving between the pages only changes what's inside them.
constexpr int kHeroX = 8, kHeroY = 52, kHeroW = 292, kHeroH = 420;
constexpr int kGridX = 308, kGridY = 52, kColW = 238, kRowH = 134, kGap = 8, kGridW = 2 * kColW + kGap;

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, kTile, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 14, 0);
    lv_obj_set_style_border_color(o, kEdge, 0);  // the app's card edge
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, int x, int y, const lv_font_t* font, lv_color_t c, const char* text = "") {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, text);
    return l;
}

/// A button the size of a tile: lighter than a tile, outlined, darker while pressed.
lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* text, const lv_font_t* font,
                 void (*onTap)(lv_event_t*), void* data = nullptr, lv_obj_t** labelOut = nullptr) {
    lv_obj_t* b = box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(b, kButton, 0);
    lv_obj_set_style_border_color(b, kEdge, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, onTap, LV_EVENT_CLICKED, data);
    lv_obj_t* l = lv_label_create(b);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, kText, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (labelOut) *labelOut = l;
    return b;
}

void text(lv_obj_t* l, const char* s) {
    if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}

void bg(lv_obj_t* o, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}

/// A chosen button is filled apricot with dark text; the rest are plain buttons.
void chosen(lv_obj_t* b, bool on) {
    bg(b, on ? kApricot : kButton);
    lv_obj_t* l = lv_obj_get_child(b, 0);
    const lv_color_t c = on ? kOnApricot : kText;
    if (l && !lv_color_eq(lv_obj_get_style_text_color(l, LV_PART_MAIN), c)) lv_obj_set_style_text_color(l, c, 0);
}

void shown(lv_obj_t* o, bool on) {
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// What to show: the expectation while there is one, else the heater.
bool showOn() { return expect.onSet ? expect.on : last.on; }
bool showThermostat() { return expect.thermostatSet ? expect.thermostat : last.thermostat; }

// ---- Taps

void onBack(lv_event_t*) {
    if (back) back();
}

void onPower(lv_event_t*) {
    if (!last.known) return;
    const bool on = !showOn();
    commands::submit(!on ? R"({"on":false})"
                         : (showThermostat() ? R"({"on":true,"thermostat":true})" : R"({"on":true,"thermostat":false})"),
                     "power");
    expect.on = on, expect.onSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
}

void onMode(lv_event_t* e) {
    if (!last.known) return;
    const bool thermostat = lv_event_get_user_data(e) != nullptr;
    if (thermostat == showThermostat()) return;
    commands::submit(thermostat ? R"({"thermostat":true})" : R"({"thermostat":false})", "mode");
    expect.thermostat = thermostat, expect.thermostatSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
}

void onStep(lv_event_t* e) {
    if (!last.known) return;
    if (!expect.tempSet || expect.tempSent) expect.temp = expect.tempSet ? expect.temp : last.setTemp;
    expect.temp += lv_event_get_user_data(e) ? 1 : -1;
    expect.tempSet = true, expect.tempSent = false;
    expect.tempPressedAt = expect.at = lv_tick_get();
    rollbackNote.clear();
}

void onGear(lv_event_t* e) {
    if (!last.known) return;
    const int g = int(intptr_t(lv_event_get_user_data(e)));
    char json[24];
    snprintf(json, sizeof json, "{\"gear\":%d}", g);
    commands::submit(json, "gear");
    expect.gear = g, expect.gearSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBackTap) {
    back = std::move(onBackTap);
    lv_obj_set_style_bg_color(scr, kBg, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    // Top bar: back where the clock is on the dashboard.
    lv_obj_t* backBtn = lv_label_create(scr);
    lv_obj_set_pos(backBtn, 16, 8);
    lv_obj_set_style_text_font(backBtn, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(backBtn, kText, 0);
    lv_label_set_text(backBtn, LV_SYMBOL_LEFT " Back");
    lv_obj_add_flag(backBtn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(backBtn, 12);
    lv_obj_add_event_cb(backBtn, onBack, LV_EVENT_CLICKED, nullptr);

    // Left: the dashboard's hero card. The heater where the battery is; inside exactly where it is.
    lv_obj_t* hero = box(scr, kHeroX, kHeroY, kHeroW, kHeroH);
    label(hero, 18, 14, &lv_font_montserrat_14, kApricot, "HEATER");
    stateLabel = label(hero, 18, 52, &lv_font_montserrat_48, kText, "-");
    supplyLabel = label(hero, 18, 136, &lv_font_montserrat_20, kDetail);
    note = label(hero, 18, 164, &lv_font_montserrat_20, kBad);
    lv_obj_t* rule = lv_obj_create(hero);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 18, 204);
    lv_obj_set_size(rule, 256, 1);
    lv_obj_set_style_bg_color(rule, kButton, 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    label(hero, 18, 222, &lv_font_montserrat_14, kApricot, "INSIDE");
    insideValue = label(hero, 14, 238, &font_big, kText, "-");

    // Right: the tile grid. Row 1 On/Off, row 2 the mode, row 3 temperature or gear.
    power = button(scr, kGridX, kGridY, kGridW, kRowH, "-", &lv_font_montserrat_48, onPower, nullptr, &powerLabel);
    const int row2 = kGridY + kRowH + kGap, row3 = row2 + kRowH + kGap;
    thermoBtn = button(scr, kGridX, row2, kColW, kRowH, "Thermostat", &lv_font_montserrat_28, onMode, (void*)1);
    manualBtn = button(scr, kGridX + kColW + kGap, row2, kColW, kRowH, "Manual", &lv_font_montserrat_28, onMode, nullptr);

    tempRow = lv_obj_create(scr);
    lv_obj_remove_style_all(tempRow);
    lv_obj_set_pos(tempRow, kGridX, row3);
    lv_obj_set_size(tempRow, kGridW, kRowH);
    lv_obj_clear_flag(tempRow, LV_OBJ_FLAG_SCROLLABLE);
    button(tempRow, 0, 0, kRowH, kRowH, "-", &lv_font_montserrat_48, onStep, nullptr);
    button(tempRow, kGridW - kRowH, 0, kRowH, kRowH, "+", &lv_font_montserrat_48, onStep, (void*)1);
    tempLabel = label(tempRow, kRowH, 40, &lv_font_montserrat_48, kText, "-");
    lv_obj_set_width(tempLabel, kGridW - 2 * kRowH);
    lv_obj_set_style_text_align(tempLabel, LV_TEXT_ALIGN_CENTER, 0);

    gearRow = lv_obj_create(scr);
    lv_obj_remove_style_all(gearRow);
    lv_obj_set_pos(gearRow, kGridX, row3);
    lv_obj_set_size(gearRow, kGridW, kRowH);
    lv_obj_clear_flag(gearRow, LV_OBJ_FLAG_SCROLLABLE);
    const int gw = (kGridW - 4 * kGap) / 5;
    for (int g = 1; g <= 5; g++) {
        char n[2] = {char('0' + g), 0};
        gears[g - 1] = button(gearRow, (g - 1) * (gw + kGap), 0, gw, kRowH, n, &lv_font_montserrat_48, onGear,
                              (void*)intptr_t(g));
    }
}

void apply(const HeaterPage& p, const commands::Status& st, Millis now) {
    (void)now;
    last = p;
    const uint32_t tick = lv_tick_get();

    // A temperature goes out once the presses stop.
    if (expect.tempSet && !expect.tempSent && tick - expect.tempPressedAt >= kTempSettle) {
        char json[24];
        snprintf(json, sizeof json, "{\"temp\":%d}", expect.temp);
        commands::submit(json, "temp");
        expect.tempSent = true;
        expect.at = tick;
    }
    // Your last tap shows until every command has finished: the heater passing through the earlier
    // ones never shows. Then what the heater shows is confirmed, and anything it doesn't rolls back.
    const bool waiting = (expect.tempSet && !expect.tempSent) || st.finished != st.submitted;
    if (!waiting) {
        if (expect.onSet && (p.on == expect.on || (!expect.on && p.coolingDown))) expect.onSet = false;
        if (expect.thermostatSet && p.thermostat == expect.thermostat) expect.thermostatSet = false;
        if (expect.gearSet && p.gear == expect.gear) expect.gearSet = false;
        if (expect.tempSet && expect.tempSent && p.setTemp == expect.temp) expect.tempSet = false;
    }
    const bool anything = expect.onSet || expect.thermostatSet || expect.gearSet || expect.tempSet;
    if (anything && !waiting) {
        rollbackNote = st.failed ? (st.why.empty() ? "no response" : st.why) : "no change";
        expect = {};
    } else if (anything && tick - expect.at >= kExpectFor) {
        rollbackNote = "no response";
        expect = {};
    }

    text(insideValue, p.inside.value.c_str());
    lv_obj_set_style_text_color(insideValue, p.inside.tone == Tone::dim ? kDim : kText, 0);
    text(stateLabel, p.state.c_str());
    text(supplyLabel, p.supply.c_str());
    text(note, rollbackNote.c_str());

    // The button says what it does, in the app's words and colours: "Turn on" filled apricot, "Turn
    // off" a plain button, "Cooling down..." while the fan runs on after turning off.
    const bool running = showOn();
    const bool cooling = p.coolingDown && !expect.onSet;
    text(powerLabel, !p.known ? "-" : cooling ? "Cooling down..." : running ? "Turn off" : "Turn on");
    chosen(power, p.known && !running && !cooling);
    const bool thermostat = showThermostat();
    chosen(thermoBtn, p.known && thermostat);
    chosen(manualBtn, p.known && !thermostat);
    shown(tempRow, !p.known || thermostat);
    shown(gearRow, p.known && !thermostat);
    const int gear = expect.gearSet ? expect.gear : p.gear;
    for (int g = 1; g <= 5; g++) chosen(gears[g - 1], gear == g);

    char t[16];
    if (!p.known) snprintf(t, sizeof t, "-");
    else snprintf(t, sizeof t, "%d°%c", expect.tempSet ? expect.temp : p.setTemp, p.fahrenheit ? 'F' : 'C');
    text(tempLabel, t);
}

void reset() {
    if (expect.tempSet && !expect.tempSent) expect.tempSet = false;
}

}  // namespace hub::heaterpage
#endif
