#include "dashboard_page.h"

#include <algorithm>
#include <cstring>

#include "theme.h"

namespace hub::page {

namespace {
using namespace theme;
using ui::label;
using ui::onBaseline;
using ui::text;
using ui::textColour;

Taps taps;
ui::StatusBar bar;
ui::Card solar, fridge, propane;
ui::StateBox heater, fan, spaceBeam;

// The frame: Inside and the battery on the left, two columns of three on the right.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kLeftW = 300;
constexpr int kInsideH = 232, kBatteryH = 182, kColW = (800 - 2 * kM - kLeftW - 2 * kG) / 2;

/// Tapping the card opens its page.
void opens(ui::StateBox& c, std::function<void()>& tap) {
    lv_obj_t* o = c.obj();  // it changes under the finger at once (StateBox); no press-in on cards
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(
        o,
        [](lv_event_t* e) {
            if (auto& f = *static_cast<std::function<void()>*>(lv_event_get_user_data(e))) f();
        },
        LV_EVENT_CLICKED, &tap);
}

// ---- Inside: the temperature with its low and high beside it; its day, a horizon from the screen's edge to now; the air, from
// another sensor, over the horizon's foot

struct Inside {
    ui::Skyline sky;
    ui::CardGraph graph;
    lv_obj_t *value{}, *day{}, *range{}, *air{}, *word{}, *left{}, *right{}, *now{}, *above{};
    static constexpr int w = kM + kLeftW, l = kM + 8, r = w - 14;  // from the screen's edge
    static constexpr int kSkyTop = 130, kSkyH = 94, kNow = w - 18, kDot = 12;

    void build(lv_obj_t* scr) {
        lv_obj_t* box = ui::plain(scr);
        lv_obj_set_pos(box, 0, kTop);
        lv_obj_set_size(box, w, kInsideH);
        // The ground, fading down into the screen.
        day = ui::rect(box, 0, kSkyTop, w, kSkyH, horizon(), 0);
        lv_obj_set_style_bg_grad_color(day, background(), 0);
        lv_obj_set_style_bg_grad_dir(day, LV_GRAD_DIR_VER, 0);
        sky.build(day, 0, 0, kNow + 1, kSkyH, ui::Skyline::Paint::cover, background(), {57, 8});
        sky.line(apricot(), 3);
        // After now: as high as now, and gone within a few pixels.
        above = ui::rect(day, kNow + 1, 0, w - kNow - 1, 0, background(), 0);
        lv_obj_t* past = ui::rect(day, kNow + 1, 0, w - kNow - 1, kSkyH, background(), 0);
        lv_obj_set_style_bg_grad_color(past, background(), 0);
        lv_obj_set_style_bg_grad_dir(past, LV_GRAD_DIR_HOR, 0);
        lv_obj_set_style_bg_main_opa(past, LV_OPA_TRANSP, 0);
        value = label(box, font::display(), ink(), "–");
        onBaseline(value, l - 4, 117);
        range = label(box, font::detail(), muted());
        lv_obj_set_style_text_line_space(range, 22 - font::detail()->line_height, 0);
        now = ui::rect(box, 0, 0, kDot, kDot, apricot(), LV_RADIUS_CIRCLE);
        air = ui::plain(box);  // word, ppm and humidity, evenly apart
        lv_obj_set_pos(air, l, 200);
        lv_obj_set_size(air, r - l, 30);
        lv_obj_set_flex_flow(air, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(air, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        word = label(air, font::title(), ink());
        left = label(air, font::detail(), muted());
        right = label(air, font::detail(), muted());
        graph.build(box, {w, kInsideH, l, w - r, 48, 142, 217, 5, background(), 0}, muted(), {6, false},
                    graph::Shows::degrees);
    }
    void apply(const Cell& c, const Cell& a, const Series& s) {
        if (strcmp(lv_label_get_text(value), c.value.c_str()) || lv_obj_get_x(range) == 0) {
            // Three digits at the full size leave no room for the low and high.
            lv_obj_set_style_text_font(value, c.value.size() > strlen("99°") ? font::hero() : font::display(), 0);
            text(value, c.value);
            onBaseline(value, l - 4, 117);
            lv_obj_update_layout(value);
            onBaseline(range, lv_obj_get_x(value) + lv_obj_get_width(value) + 8, 93);
        }
        textColour(value, c.heard ? ui::toneColour(c.tone) : muted());
        ui::faded(value, c.stale), ui::faded(range, c.stale), ui::fillFaded(day, c.stale), sky.faded(c.stale);
        text(range, c.range);
        sky.set(c.heard ? s.points : std::vector<int16_t>{}, {6, false}), graph.apply(s, c.stale);
        // The dot is now, or the last reading there is; without a day yet, in the middle.
        const auto at = sky.latest();
        ui::shown(day, at.has_value());
        const int x = at ? at->x : kNow, y = kSkyTop + (at ? at->y : 33);
        if (lv_obj_get_style_x(now, LV_PART_MAIN) != x - kDot / 2 ||
            lv_obj_get_style_y(now, LV_PART_MAIN) != y - kDot / 2)
            lv_obj_set_pos(now, x - kDot / 2, y - kDot / 2);
        // Nothing goes on past a reading that isn't the latest half hour's.
        const int over = at && at->x == kNow ? at->y : kSkyH;
        if (lv_obj_get_style_height(above, LV_PART_MAIN) != over) lv_obj_set_height(above, over);
        ui::shown(now, c.heard);
        // As dim as its line, but opaque, or the line shows through it.
        ui::bgColour(now, c.stale ? lv_color_mix(apricot(), background(), LV_OPA_60) : apricot());
        std::string w = a.value;
        if (a.heard) w[0] = char(std::tolower(w[0]));
        text(word, "Air " + w);
        textColour(word, a.heard ? ui::toneColour(a.tone) : muted());
        text(left, a.left), text(right, a.right);
        ui::faded(air, a.stale);
    }
} inside;

struct Battery {
    ui::Freshness fresh;
    ui::Backdrop back;
    ui::CardGraph graph;
    lv_obj_t *box{}, *body{}, *value{}, *unit{}, *range{}, *left{}, *right{}, *endless{};
    static constexpr int l = 17, r = kLeftW - 2 - 17, w = r - l, kValueBase = 119;

    void build(lv_obj_t* scr) {
        box = ui::panel(scr, kM, kTop + kInsideH + kG, kLeftW, kBatteryH);
        back.build(box, kLeftW - 2, kBatteryH - 2, ui::Backdrop::Kind::across, batteryFill());
        onBaseline(label(box, font::icon(), forest(), icon::battery), l - 1, 31);
        onBaseline(label(box, font::title(), forest(), "Battery"), l + 24, 28);
        fresh.build(box, l, 28, forest());
        body = ui::plain(box);
        lv_obj_set_size(body, kLeftW - 2, kBatteryH - 2);
        value = label(body, font::hero(), ink(), "–");
        onBaseline(value, l - 3, kValueBase);
        unit = label(body, font::heading(), muted());
        range = label(body, font::detail(), muted());
        ui::endsAt(range, r, kValueBase);
        left = label(body, font::body(), ink());
        lv_label_set_long_mode(left, LV_LABEL_LONG_DOT);
        lv_obj_set_width(left, w);
        onBaseline(left, l, 162);
        right = label(body, font::body(), muted());
        ui::endsAt(right, r, 162);
        endless = label(body, font::iconEndless(), muted(), icon::endless);
        lv_obj_update_layout(endless);
        // In the middle of the words' capitals. The icon has 1 px of its own at its right.
        lv_obj_set_pos(endless, r + 1 - lv_obj_get_width(endless), 156 - lv_obj_get_height(endless) / 2);
        ui::shown(endless, false);
        graph.build(box, {kLeftW - 2, kBatteryH - 2, l, l, 48, 90, 163, 5, card(), size::cardRadius - 1}, forest(),
                    {10, false}, graph::Shows::percent);
    }
    void apply(const Cell& c, const Series& s) {
        const bool warned = !c.warning.empty();
        ui::borderColour(box, warned && !c.stale ? rust() : cardEdge());
        fresh.apply(c.heard, c.stale, c.age);
        ui::faded(body, c.stale), back.faded(c.stale);
        textColour(value, c.heard ? ui::toneColour(c.tone) : muted());
        if (strcmp(lv_label_get_text(value), c.value.c_str()) || lv_obj_get_x(unit) == 0) {
            text(value, c.value);
            lv_obj_update_layout(value);
            onBaseline(unit, lv_obj_get_x(value) + lv_obj_get_width(value) + 3, kValueBase);
            // Three digits leave no room beside the %: the day's range goes over it.
            ui::endsAt(range, r, c.value.size() > 2 ? kValueBase - 31 : kValueBase);
        }
        text(unit, c.unit);
        text(range, c.range);
        graph.apply(c.heard ? s : Series{}, c.stale);
        back.level(c.meter, ui::toneFill(c.tone, batteryFill()));
        text(left, warned ? c.warning : c.left);
        textColour(left, warned ? rust() : ink());
        text(right, warned ? "" : c.right);
        textColour(right, c.rightTone == Tone::normal ? muted() : ui::toneColour(c.rightTone));
        ui::shown(endless, c.endless && !warned);
    }
} battery;
}  // namespace

void build(lv_obj_t* scr, Taps t) {
    taps = std::move(t);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(
        scr, nullptr, {}, nullptr,
        [](lv_event_t*) {
            if (taps.settings) taps.settings();
        },
        [](lv_event_t*) {
            if (taps.level) taps.level();
        });
    inside.build(scr);
    battery.build(scr);

    constexpr int x0 = kM + kLeftW + kG, x1 = x0 + kColW + kG, rowGap = (480 - kG - kTop - 3 * ui::Card::kH) / 2;
    auto y = [](int row) { return kTop + row * (ui::Card::kH + rowGap); };
    heater.build(scr, x0, y(0), kColW, {icon::heater, "Heater", apricot(), apricotPressed(), apricotTrack()});
    fan.build(scr, x1, y(0), kColW, {icon::fan, "Fan", teal(), tealPressed(), tealTrack()});
    using Back = ui::Backdrop::Kind;
    solar.build(scr, x0, y(1), kColW,
                {icon::solar, "Solar", mustard(), solarFill(), Back::sun, {50, true}, graph::Shows::watts});
    fridge.build(
        scr, x1, y(1), kColW,
        {icon::fridge, "Fridge", glacier(), fridgeFill(), Back::day, {40, false}, graph::Shows::tenthsOfDegrees});
    propane.build(scr, x0, y(2), kColW, {icon::propane, "Propane", teak(), propaneFill(), Back::up});
    spaceBeam.build(scr, x1, y(2), kColW, {icon::starlink, "Space Beam", dusk(), duskPressed(), dusk(), false, true});
    opens(heater, taps.heater);
    opens(fan, taps.fan);
    opens(spaceBeam, taps.spaceBeam);
}

void apply(const Dashboard& d, const ui::Status& s) {
    bar.apply(s);
    inside.apply(d.inside, d.air, d.day.inside);
    battery.apply(d.battery, d.day.battery);
    heater.apply(d.heater);
    fan.apply(d.fan);
    solar.apply(d.solar, &d.day.solar, &d.day.solarToday);
    fridge.apply(d.fridge, &d.day.fridge);
    propane.apply(d.propane);
    spaceBeam.apply(d.spaceBeam);
}

}  // namespace hub::page
