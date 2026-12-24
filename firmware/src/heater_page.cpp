#include "heater_page.h"

#include <lvgl.h>

#include <cstdio>
#include <cstring>

#include "commands.h"
#include "theme.h"
#include "ui.h"

namespace hub::heaterpage {

namespace {
using namespace theme;
using ui::text;

// Temperature presses wait this long for another before going out as one command.
constexpr Millis kTempSettle = 1500;

std::function<void()> back;
HeaterPage last;  // the heater as last read: the controls act on it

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

// The dashboard's frame (docs/DESIGN.md): the inside card where the left column is, the controls in
// the right column.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX;
constexpr int kPowerH = 104, kModeH = 76, kCtlY = kTop + kPowerH + kG + kModeH + kG, kCtlH = kBottom - kCtlY;

ui::StatusBar bar;
ui::Sparkline spark;
lv_obj_t *insideAge, *insideDot, *insideValue, *insideLowHigh, *stateLabel, *supplyLabel, *note;
lv_obj_t *power, *powerIcon, *powerLabel, *thermoBtn, *manualBtn, *tempRow, *tempLabel, *gearRow, *gears[5];

// The mode switch: an apricot pill that slides behind the chosen side (Thermostat or Manual).
lv_obj_t* modeThumb;
int thumbX[2] = {};  // [manual, thermostat]
int thumbSide = -1;  // where it is or is going; -1 not placed yet (or hidden)
constexpr uint32_t kSlideMs = 180;

/// The label the pill is under is dark (readable on apricot), the other ink: they swap as the pill
/// passes the middle, not when tapped.
void modeLabels() {
    const bool placed = thumbSide >= 0;
    const bool onThermostat = placed && lv_obj_get_x(modeThumb) < (thumbX[0] + thumbX[1]) / 2;
    ui::textColour(lv_obj_get_child(thermoBtn, 0), placed && onThermostat ? background() : ink());
    ui::textColour(lv_obj_get_child(manualBtn, 0), placed && !onThermostat ? background() : ink());
}

void slideThumb(bool thermostat, bool known) {
    ui::shown(modeThumb, known);
    if (!known) return thumbSide = -1, modeLabels();
    const int side = thermostat ? 1 : 0;
    if (side == thumbSide) return;
    const bool first = thumbSide < 0;
    thumbSide = side;
    lv_anim_delete(modeThumb, nullptr);
    if (first) return lv_obj_set_x(modeThumb, thumbX[side]), modeLabels();  // no slide on the first showing
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, modeThumb);
    lv_anim_set_values(&a, lv_obj_get_x(modeThumb), thumbX[side]);
    lv_anim_set_duration(&a, kSlideMs);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t x) {
        lv_obj_set_x(static_cast<lv_obj_t*>(o), x);
        modeLabels();
    });
    lv_anim_start(&a);
}

/// A button: filled with cardEdge (apricot when chosen), its label centred, faded while pressed.
lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, int radius, const char* s, const lv_font_t* font,
                 void (*onTap)(lv_event_t*), void* data = nullptr) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, radius, 0);
    lv_obj_set_style_bg_color(b, cardEdge(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);  // cheap: only the fill dims
    ui::pressable(b, w >= 200 ? 4 : 3);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    if (onTap) lv_obj_add_event_cb(b, onTap, LV_EVENT_CLICKED, data);
    lv_obj_t* l = ui::label(b, font, ink(), s);
    lv_obj_center(l);
    return b;
}

/// The chosen button is apricot with dark text (readable on apricot); the rest plain.
void chosen(lv_obj_t* b, bool on, lv_color_t off = cardEdge()) {
    ui::bgColour(b, on ? apricot() : off);
    for (uint32_t i = 0; i < lv_obj_get_child_count(b); i++) ui::textColour(lv_obj_get_child(b, i), on ? background() : ink());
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

void onStep(int by, bool, bool held) {
    if (!last.known) return;
    if (held && !last.goesOn(expect.tempSet ? expect.temp : last.setTemp, by)) return;  // the end of its range
    if (!expect.tempSet || expect.tempSent) expect.temp = expect.tempSet ? expect.temp : last.setTemp;
    expect.temp += by;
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
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Heater", apricot(), onBack);

    // Left: inside, as on the dashboard but taller (its day below it), then the heater's state.
    lv_obj_t* left = ui::edgedPanel(scr, kM, kTop, kLeftW, kBottom - kTop, apricot());
    constexpr int padL = size::accentEdge + 18, innerW = kLeftW - padL - 18 - 2;
    ui::onBaseline(ui::label(left, font::icon(), apricot(), icon::inside), padL - 2, 31);
    ui::onBaseline(ui::label(left, font::title(), apricot(), "INSIDE"), padL + 22, 28);
    insideAge = ui::label(left, font::title(), muted(), "");
    lv_obj_set_width(insideAge, 80);
    lv_obj_set_style_text_align(insideAge, LV_TEXT_ALIGN_RIGHT, 0);
    ui::onBaseline(insideAge, padL + innerW - 80, 28);
    insideDot = lv_obj_create(left);
    lv_obj_remove_style_all(insideDot);
    lv_obj_clear_flag(insideDot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(insideDot, 7, 7);
    lv_obj_set_style_radius(insideDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(insideDot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(insideDot, apricot(), 0);
    insideValue = ui::label(left, font::hero(), ink(), "–");
    ui::onBaseline(insideValue, padL - 3, 120);
    spark.build(left, padL, 138, innerW, 60, apricot(), {6, false});
    insideLowHigh = ui::label(left, font::detail(), muted(), "");
    ui::onBaseline(insideLowHigh, padL, 224);
    lv_obj_t* rule = lv_obj_create(left);
    lv_obj_remove_style_all(rule);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(rule, padL, 244);
    lv_obj_set_size(rule, innerW, 1);
    lv_obj_set_style_bg_color(rule, cardEdge(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    stateLabel = ui::label(left, font::heading(), ink(), "–");
    ui::onBaseline(stateLabel, padL, 284);
    supplyLabel = ui::label(left, font::body(), muted(), "");
    lv_obj_set_width(supplyLabel, innerW);
    lv_obj_set_style_text_align(supplyLabel, LV_TEXT_ALIGN_RIGHT, 0);
    ui::onBaseline(supplyLabel, padL, 284);
    note = ui::label(left, font::detail(), rust(), "");
    lv_obj_set_width(note, innerW);
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    ui::onBaseline(note, padL, 316);

    // Right: the power button, the mode switch, then the set temperature (thermostat) or gear (manual).
    power = button(scr, kRightX, kTop, kRightW, kPowerH, size::cardRadius, "", font::word(), onPower);
    powerLabel = lv_obj_get_child(power, 0);
    powerIcon = ui::label(power, font::iconLarge(), ink(), icon::power);
    lv_obj_set_flex_flow(power, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(power, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(power, 14, 0);
    lv_obj_move_to_index(powerIcon, 0);

    lv_obj_t* mode = ui::panel(scr, kRightX, kTop + kPowerH + kG, kRightW, kModeH);
    constexpr int segW = (kRightW - 2 - 3 * 6) / 2, segH = kModeH - 2 - 12;
    thumbX[1] = 6, thumbX[0] = 12 + segW;
    modeThumb = lv_obj_create(mode);
    lv_obj_remove_style_all(modeThumb);
    lv_obj_clear_flag(modeThumb, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(modeThumb, thumbX[1], 6);
    lv_obj_set_size(modeThumb, segW, segH);
    lv_obj_set_style_radius(modeThumb, size::cardRadius - 5, 0);
    lv_obj_set_style_bg_color(modeThumb, apricot(), 0);
    lv_obj_set_style_bg_opa(modeThumb, LV_OPA_COVER, 0);
    lv_obj_add_flag(modeThumb, LV_OBJ_FLAG_HIDDEN);
    // The two sides: just labels over the card (the pill shows the choice), a faint fill while pressed.
    thermoBtn = button(mode, thumbX[1], 6, segW, segH, size::cardRadius - 5, "Thermostat", font::heading(), onMode, (void*)1);
    manualBtn = button(mode, thumbX[0], 6, segW, segH, size::cardRadius - 5, "Manual", font::heading(), onMode, nullptr);
    for (lv_obj_t* b : {thermoBtn, manualBtn}) {
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_50, LV_STATE_PRESSED);
    }

    lv_obj_t* ctl = ui::panel(scr, kRightX, kCtlY, kRightW, kCtlH);
    constexpr int innerH = kCtlH - 2, key = 112;
    tempRow = lv_obj_create(ctl);
    lv_obj_remove_style_all(tempRow);
    lv_obj_clear_flag(tempRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(tempRow, kRightW - 2, innerH);
    ui::stepButton(button(tempRow, 16, (innerH - key) / 2, key, key, LV_RADIUS_CIRCLE, icon::minus, font::iconLarge(), nullptr),
                   Hold::Kind::degrees, -1, onStep);
    ui::stepButton(button(tempRow, kRightW - 2 - 16 - key, (innerH - key) / 2, key, key, LV_RADIUS_CIRCLE, icon::plus, font::iconLarge(), nullptr),
                   Hold::Kind::degrees, 1, onStep);
    lv_obj_t* setTitle = ui::label(tempRow, font::title(), muted(), "SET");
    lv_obj_set_width(setTitle, kRightW - 2);
    lv_obj_set_style_text_align(setTitle, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(setTitle, 0, innerH / 2 - 34);
    tempLabel = ui::label(tempRow, font::hero(), ink(), "–");
    lv_obj_set_width(tempLabel, kRightW - 2);
    lv_obj_set_style_text_align(tempLabel, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(tempLabel, 0, innerH / 2 + 40);

    gearRow = lv_obj_create(ctl);
    lv_obj_remove_style_all(gearRow);
    lv_obj_clear_flag(gearRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(gearRow, kRightW - 2, innerH);
    lv_obj_t* gearTitle = ui::label(gearRow, font::title(), muted(), "GEAR");
    lv_obj_set_width(gearTitle, kRightW - 2);
    lv_obj_set_style_text_align(gearTitle, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(gearTitle, 0, 36);
    constexpr int gw = (kRightW - 2 - 2 * 16 - 4 * kG) / 5;
    for (int g = 1; g <= 5; g++) {
        char n[2] = {char('0' + g), 0};
        gears[g - 1] = button(gearRow, 16 + (g - 1) * (gw + kG), 52, gw, key, size::cardRadius - 4, n, font::value(),
                              onGear, (void*)intptr_t(g));
    }
}

void apply(const HeaterPage& p, const ui::Status& s, const commands::Status& st, Millis now) {
    (void)now;
    last = p;
    const uint32_t tick = lv_tick_get();

    // A temperature goes out once the presses stop.
    if (expect.tempSet && !expect.tempSent && !ui::holding() && tick - expect.tempPressedAt >= kTempSettle) {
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

    // Inside, as on the dashboard.
    bar.apply(s);
    text(insideValue, p.inside.value);
    ui::textColour(insideValue, p.inside.heard ? ui::toneColour(p.inside.tone) : muted());
    const lv_opa_t opa = p.inside.stale ? LV_OPA_50 : LV_OPA_COVER;
    if (lv_obj_get_style_text_opa(insideValue, LV_PART_MAIN) != opa) lv_obj_set_style_text_opa(insideValue, opa, 0);
    const bool moved = strcmp(lv_label_get_text(insideAge), p.inside.age.c_str()) != 0 || lv_obj_get_x(insideDot) == 0;
    text(insideAge, p.inside.age);
    if (moved) {  // the dot sits just left of the age's text
        lv_obj_update_layout(insideAge);
        lv_point_t sz;
        lv_text_get_size(&sz, p.inside.age.c_str(), font::title(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_obj_set_pos(insideDot, lv_obj_get_x(insideAge) + 80 - sz.x - 13, lv_obj_get_y(insideAge) +
                                                                            (lv_obj_get_height(insideAge) - 7) / 2);
    }
    ui::shown(insideDot, p.inside.heard);
    ui::statusDot(insideDot, apricot(), !p.inside.stale);
    text(insideLowHigh, p.inside.left);
    spark.set(p.insideDay);
    text(stateLabel, p.state);
    ui::textColour(stateLabel, last.known && p.state.rfind("Fault", 0) == 0 ? rust() : ink());
    text(supplyLabel, p.supply);
    text(note, rollbackNote);

    // The button says what it does, in the app's words: "Turn on" filled apricot, "Turn off" plain,
    // "Cooling down" while the fan runs on after turning off.
    const bool running = showOn();
    const bool cooling = p.coolingDown && !expect.onSet;
    text(powerLabel, !p.known ? "–" : cooling ? "Cooling down" : running ? "Turn off" : "Turn on");
    ui::shown(powerIcon, p.known && !cooling);
    chosen(power, p.known && !running && !cooling);
    const bool thermostat = showThermostat();
    slideThumb(thermostat, p.known);
    ui::shown(tempRow, !p.known || thermostat);
    ui::shown(gearRow, p.known && !thermostat);
    const int gear = expect.gearSet ? expect.gear : p.gear;
    for (int g = 1; g <= 5; g++) chosen(gears[g - 1], gear == g);

    char t[16];
    if (!p.known) snprintf(t, sizeof t, "–");
    else snprintf(t, sizeof t, "%d°", expect.tempSet ? expect.temp : p.setTemp);
    text(tempLabel, t);
}

void reset() {
    if (expect.tempSet && !expect.tempSent) expect.tempSet = false;
}

}  // namespace hub::heaterpage
