#ifdef HUB_BOARD_WAVESHARE
#include "dashboard_page.h"

#include <lvgl.h>

#include <cstring>

#include "theme.h"

LV_FONT_DECLARE(font_big);

namespace hub::page {

namespace {
// ---- Look: one place for colours, fonts and geometry.

// Juno's dark theme (theme.h, from Juno/Theme.swift).
const lv_color_t kBg = theme::background(), kTile = theme::card(), kRule = theme::cardEdge(), kText = theme::ink(),
                 kDim = theme::muted(), kDetail = theme::muted();

lv_color_t colour(Tone t) {
    switch (t) {
        case Tone::normal: return kText;
        case Tone::dim: return kDim;
        case Tone::good: return theme::forest();
        case Tone::warn: return theme::mustard();
        case Tone::bad: return theme::rust();
    }
    return kText;
}

constexpr int kW = 800;

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, kTile, 0);
    lv_obj_set_style_border_color(o, theme::cardEdge(), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 14, 0);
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

// ---- Applying changes. Setting a label's text or colour, even to the same value, makes LVGL redraw
// it, so both compare first.

void text(lv_obj_t* l, const std::string& s) {
    if (strcmp(lv_label_get_text(l), s.c_str())) lv_label_set_text(l, s.c_str());
}

void tone(lv_obj_t* l, Tone t) {
    const lv_color_t c = colour(t);
    if (!lv_color_eq(lv_obj_get_style_text_color(l, LV_PART_MAIN), c)) lv_obj_set_style_text_color(l, c, 0);
}

struct Widgets {
    lv_obj_t *value, *detail;
    void apply(const Cell& c) const {
        text(value, c.value);
        tone(value, c.tone);
        text(detail, c.detail);
    }
};

/// A device tile; its title in the device's colour, as on Juno's cards.
Widgets tile(lv_obj_t* parent, int x, int y, int w, int h, const char* title, lv_color_t tint) {
    lv_obj_t* b = box(parent, x, y, w, h);
    label(b, 16, 12, &lv_font_montserrat_14, tint, title);
    return {label(b, 16, 34, &lv_font_montserrat_48, kText), label(b, 16, h - 34, &lv_font_montserrat_20, kDetail)};
}

lv_obj_t *clockLabel, *linkLabel, *batteryVA;
std::function<void()> heaterTap;
Widgets battery, inside, solar, heater, fridge, propane, starlink, air;
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onHeaterTap) {
    heaterTap = std::move(onHeaterTap);
    lv_obj_set_style_bg_color(scr, kBg, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    // Top bar
    clockLabel = label(scr, 16, 8, &lv_font_montserrat_28, kText, "--:--");
    linkLabel = label(scr, kW - 16 - 600, 14, &lv_font_montserrat_20, kDim);
    lv_obj_set_width(linkLabel, 600);
    lv_obj_set_style_text_align(linkLabel, LV_TEXT_ALIGN_RIGHT, 0);

    // Left: battery and inside temperature, the two biggest numbers.
    lv_obj_t* hero = box(scr, 8, 52, 292, 420);
    label(hero, 18, 14, &lv_font_montserrat_14, theme::forest(), "BATTERY");
    battery = {label(hero, 14, 30, &font_big, kText, "-"), label(hero, 18, 164, &lv_font_montserrat_20, kDetail)};
    batteryVA = label(hero, 18, 136, &lv_font_montserrat_20, kDetail);
    lv_obj_t* rule = lv_obj_create(hero);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 18, 204);
    lv_obj_set_size(rule, 256, 1);
    lv_obj_set_style_bg_color(rule, kRule, 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    label(hero, 18, 222, &lv_font_montserrat_14, theme::apricot(), "INSIDE");  // the heater's room sensor
    inside = {label(hero, 14, 238, &font_big, kText, "-"), label(hero, 18, 344, &lv_font_montserrat_20, kDetail)};

    // Right: two columns of three.
    constexpr int x0 = 308, colW = 238, rowH = 134, gap = 8, y0 = 52, x1 = x0 + colW + gap;
    solar = tile(scr, x0, y0, colW, rowH, "SOLAR", theme::mustard());
    heater = tile(scr, x1, y0, colW, rowH, "HEATER", theme::apricot());
    // Tapping the heater tile opens its page (the tile is the value label's parent).
    lv_obj_t* heaterBox = lv_obj_get_parent(heater.value);
    lv_obj_add_flag(heaterBox, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(heaterBox, theme::cardEdge(), LV_STATE_PRESSED);
    lv_obj_add_event_cb(heaterBox, [](lv_event_t*) { if (heaterTap) heaterTap(); }, LV_EVENT_CLICKED, nullptr);
    fridge = tile(scr, x0, y0 + rowH + gap, colW, rowH, "FRIDGE", theme::glacier());
    propane = tile(scr, x1, y0 + rowH + gap, colW, rowH, "PROPANE", theme::teak());
    starlink = tile(scr, x0, y0 + 2 * (rowH + gap), colW, rowH, "STARLINK", theme::dusk());
    air = tile(scr, x1, y0 + 2 * (rowH + gap), colW, rowH, "AIR", theme::muted());  // not in the app: no colour of its own
}

void apply(const Dashboard& d, const StatusBar& s) {
    if (!s.clock.empty()) text(clockLabel, s.clock);
    text(linkLabel, s.link);
    battery.apply(d.battery);
    text(batteryVA, d.batteryVA);
    inside.apply(d.inside);
    solar.apply(d.solar);
    heater.apply(d.heater);
    fridge.apply(d.fridge);
    propane.apply(d.propane);
    starlink.apply(d.starlink);
    air.apply(d.air);
}

}  // namespace hub::page
#endif
