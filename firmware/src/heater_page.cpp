#include "heater_page.h"

#include <lvgl.h>

#include <cstdio>
#include <optional>

#include "commands.h"
#include "theme.h"
#include "ui.h"
#include "uptime.h"

namespace hub::heaterpage {

namespace {
using namespace theme;
using ui::text;

// Temperature presses wait this long for another before going out as one command.
constexpr Millis kTempSettle = 1500;

std::function<void()> back;
HeaterPage last;  // the heater as last read: the controls act on it
ui::Status lastBar;

// Optimistic UI: a tap shows its result at once. When every command the page sent has finished, the
// heater's state read back decides: what it shows stays, anything it doesn't rolls back at once (with
// the hub's reason, or "no change"). kExpectFor is only a last resort if a command never finishes.
constexpr Millis kExpectFor = 30 * kSecond;
std::string rollbackNote;  // until the next tap, leaving, or the heater doing something else
int noteState = 0;         // the heater's state it was about
struct Expected {
    bool on = false, onSet = false;
    bool thermostat = false, thermostatSet = false;
    int gear = 0;
    bool gearSet = false;
    int temp = 0;
    bool tempSet = false, tempSent = false;
    uint32_t at = 0, tempPressedAt = 0;
} expect;

// The dashboard's frame (docs/DESIGN.md): the state and inside where the left column is, the controls in
// the right column.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX;
constexpr int kPowerH = 92, kModeH = 78, kCtlY = kTop + kPowerH + kG + kModeH + kG, kCtlH = kBottom - kCtlY;

ui::StatusBar bar;
ui::StateBox box;
ui::InsideBlock inside;
lv_obj_t *power, *powerIcon, *powerLabel, *thermoBtn, *manualBtn, *tempRow, *tempLabel, *gearRow, *gears[5];

// The mode switch: a pill that slides behind the chosen side (Thermostat or Manual).
lv_obj_t* modeThumb;
int thumbX[2] = {};  // [manual, thermostat]
int thumbSide = -1;  // where it is or is going; -1 not placed yet (or hidden)
constexpr uint32_t kSlideMs = 180;

void slideThumb(bool thermostat, bool known) {
    ui::shown(modeThumb, known);
    if (!known) return void(thumbSide = -1);
    const int side = thermostat ? 1 : 0;
    if (side == thumbSide) return;
    const bool first = thumbSide < 0;
    thumbSide = side;
    lv_anim_delete(modeThumb, nullptr);
    if (first) return lv_obj_set_x(modeThumb, thumbX[side]);  // no slide on the first showing
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, modeThumb);
    lv_anim_set_values(&a, lv_obj_get_x(modeThumb), thumbX[side]);
    lv_anim_set_duration(&a, kSlideMs);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t x) { lv_obj_set_x(static_cast<lv_obj_t*>(o), x); });
    lv_anim_start(&a);
}

/// A button: filled with cardEdge, its label centred, faded while pressed.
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

/// The power button: "Turn on" is the bright one; the rest is a plain card with an edge. Never the heater's colour, so
/// it can't be taken for "on".
void bright(bool on) {
    ui::bgColour(power, on ? ink() : card());
    ui::borderColour(power, on ? ink() : chosen());
    ui::textColour(powerIcon, on ? background() : ink());
}

// What to show: the expectation while there is one, else the heater.
bool showOn() { return expect.onSet ? expect.on : last.on; }
bool showThermostat() { return expect.thermostatSet ? expect.thermostat : last.thermostat; }

/// After a tap: what it changed shows at once, not at the next second's refresh.
void redraw() { apply(last, lastBar, commands::status(), nowMs()); }

void sendTemp() {
    char json[24];
    snprintf(json, sizeof json, "{\"temp\":%d}", expect.temp);
    commands::submit(json, "temp");
    expect.tempSent = true;
    expect.at = lv_tick_get();
}

// ---- Taps

void onBack(lv_event_t*) {
    if (back) back();
}

void onPower(lv_event_t*) {
    if (!last.known) return;
    const bool on = !showOn();
    commands::submit(
        !on ? R"({"on":false})"
            : (showThermostat() ? R"({"on":true,"thermostat":true})" : R"({"on":true,"thermostat":false})"),
        "power");
    expect.on = on, expect.onSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
    redraw();
}

void onMode(lv_event_t* e) {
    if (!last.known) return;
    const bool thermostat = lv_event_get_user_data(e) != nullptr;
    if (thermostat == showThermostat()) return;
    commands::submit(thermostat ? R"({"thermostat":true})" : R"({"thermostat":false})", "mode");
    expect.thermostat = thermostat, expect.thermostatSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
    redraw();
}

void onStep(int by, bool, bool held) {
    if (!last.known) return;
    if (held && !last.goesOn(expect.tempSet ? expect.temp : last.setTemp, by)) return;  // the end of its range
    if (!expect.tempSet || expect.tempSent) expect.temp = expect.tempSet ? expect.temp : last.setTemp;
    expect.temp += by;
    expect.tempSet = true, expect.tempSent = false;
    expect.tempPressedAt = expect.at = lv_tick_get();
    rollbackNote.clear();
    redraw();
}

void onGear(lv_event_t* e) {
    if (!last.known) return;
    const int g = int(intptr_t(lv_event_get_user_data(e)));
    char json[24];
    snprintf(json, sizeof json, "{\"gear\":%d}", g);
    commands::submit(json, "gear");
    expect.gear = g, expect.gearSet = true, expect.at = lv_tick_get();
    rollbackNote.clear();
    redraw();
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBackTap) {
    back = std::move(onBackTap);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Heater", apricot(), onBack);

    // Left: what it's doing, then inside and its day.
    box.build(scr, kM, kTop, kLeftW, {icon::heater, "Heater", apricot(), apricotPressed(), apricotTrack(), true});
    inside.build(scr, kM, kTop + ui::StateBox::kPageH, kLeftW, kBottom - kTop - ui::StateBox::kPageH, muted(),
                 {6, false});

    // Right: the power button, the mode switch, then the set temperature (thermostat) or gear (manual).
    power = button(scr, kRightX, kTop, kRightW, kPowerH, size::cardRadius, "", font::word(), onPower);
    powerLabel = lv_obj_get_child(power, 0);
    powerIcon = ui::label(power, font::iconLarge(), ink(), icon::power);
    lv_obj_set_style_border_width(power, size::stateEdge, 0);
    lv_obj_set_flex_flow(power, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(power, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(power, 12, 0);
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
    lv_obj_set_style_bg_color(modeThumb, chosen(), 0);
    lv_obj_set_style_bg_opa(modeThumb, LV_OPA_COVER, 0);
    lv_obj_add_flag(modeThumb, LV_OBJ_FLAG_HIDDEN);
    // The two sides: just labels over the card (the pill shows the choice), a faint fill while pressed.
    thermoBtn =
        button(mode, thumbX[1], 6, segW, segH, size::cardRadius - 5, "Thermostat", font::heading(), onMode, (void*)1);
    manualBtn =
        button(mode, thumbX[0], 6, segW, segH, size::cardRadius - 5, "Manual", font::heading(), onMode, nullptr);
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
    ui::stepButton(
        button(tempRow, 16, (innerH - key) / 2, key, key, LV_RADIUS_CIRCLE, icon::minus, font::iconLarge(), nullptr),
        Hold::Kind::degrees, -1, onStep);
    ui::stepButton(button(tempRow, kRightW - 2 - 16 - key, (innerH - key) / 2, key, key, LV_RADIUS_CIRCLE, icon::plus,
                          font::iconLarge(), nullptr),
                   Hold::Kind::degrees, 1, onStep);
    lv_obj_t* setTitle = ui::label(tempRow, font::title(), muted(), "Set temperature");
    lv_obj_set_width(setTitle, kRightW - 2);
    lv_obj_set_style_text_align(setTitle, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(setTitle, 0, innerH / 2 - 36);
    tempLabel = ui::label(tempRow, font::hero(), ink(), "–");
    lv_obj_set_width(tempLabel, kRightW - 2);
    lv_obj_set_style_text_align(tempLabel, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(tempLabel, 0, innerH / 2 + 47);

    gearRow = lv_obj_create(ctl);
    lv_obj_remove_style_all(gearRow);
    lv_obj_clear_flag(gearRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(gearRow, kRightW - 2, innerH);
    lv_obj_t* gearTitle = ui::label(gearRow, font::title(), muted(), "Level");
    lv_obj_set_width(gearTitle, kRightW - 2);
    lv_obj_set_style_text_align(gearTitle, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(gearTitle, 0, 31);
    constexpr int gw = (kRightW - 2 - 2 * 16 - 4 * kG) / 5;
    for (int g = 1; g <= 5; g++) {
        char n[2] = {char('0' + g), 0};
        gears[g - 1] = button(gearRow, 16 + (g - 1) * (gw + kG), 50, gw, innerH - 50 - 16, size::cardRadius - 4, n,
                              font::value(), onGear, (void*)intptr_t(g));
    }
}

void apply(const HeaterPage& p, const ui::Status& s, const commands::Status& st, Millis now) {
    (void)now;
    last = p, lastBar = s;
    const uint32_t tick = lv_tick_get();

    // A temperature goes out once the presses stop.
    if (expect.tempSet && !expect.tempSent && !ui::holding() && tick - expect.tempPressedAt >= kTempSettle) sendTemp();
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
        noteState = p.status.machineState;
        rollbackNote = st.failed ? (st.why.empty() ? "No response" : st.why) : "No change";
        expect = {};
    } else if (anything && tick - expect.at >= kExpectFor) {
        noteState = p.status.machineState;
        rollbackNote = "No response";
        expect = {};
    } else if (p.status.machineState != noteState) {
        rollbackNote.clear();
    }

    // What it's doing: the heater's own word, with your taps on top. "Starting…" until it says it's on.
    bar.apply(s);
    juno::velit::Status h = p.status;
    h.thermostatMode = showThermostat();
    if (expect.tempSet) h.setTemp = expect.temp;
    if (expect.gearSet) h.gear = expect.gear;
    std::optional<bool> starting;
    if (expect.onSet && (expect.on ? !p.on : p.on)) starting = expect.on;
    StateCard c;
    if (p.known) c.state = heaterState(h, starting, rollbackNote.empty() ? p.warning : rollbackNote);
    c.heard = p.known, c.stale = p.inside.stale, c.age = p.inside.age;  // read together
    box.apply(c, p.supply);
    inside.apply(p.inside, p.insideDay, p.inside.left, p.inside.stale);

    // The button says what it does, in the app's words. "Cooling down" while the fan runs on after turning off:
    // a tap still turns it on.
    const bool running = showOn();
    const bool cooling = p.coolingDown && !expect.onSet;
    text(powerLabel, !p.known ? "–" : cooling ? "Cooling down" : running ? "Turn off" : "Turn on");
    ui::shown(powerIcon, p.known && !cooling);
    const bool turnsOn = p.known && !running && !cooling;
    bright(turnsOn);
    ui::textColour(powerLabel, !p.known ? muted() : turnsOn ? background() : ink());
    const bool thermostat = showThermostat();
    slideThumb(thermostat, p.known);
    ui::shown(tempRow, !p.known || thermostat);
    ui::shown(gearRow, p.known && !thermostat);
    const int gear = expect.gearSet ? expect.gear : p.gear;
    for (int g = 1; g <= 5; g++) ui::bgColour(gears[g - 1], gear == g ? chosen() : cardEdge());

    char t[16];
    if (!p.known) snprintf(t, sizeof t, "–");
    else snprintf(t, sizeof t, "%d°", expect.tempSet ? expect.temp : p.setTemp);
    text(tempLabel, t);
}

void reset() {
    if (expect.tempSet && !expect.tempSent) sendTemp();
    rollbackNote.clear();
}

}  // namespace hub::heaterpage
