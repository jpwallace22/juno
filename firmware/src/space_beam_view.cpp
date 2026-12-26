#include "space_beam_view.h"

#include <algorithm>
#include <array>
#include <vector>

#include "theme.h"

namespace hub::beampage {

namespace {
using namespace theme;
using ui::label;
using ui::onBaseline;
using ui::text;
using ui::textColour;

std::function<void()> back;

// The heater page's frame: what it's doing on the left, three cards on the right.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX;
constexpr int kLowH = 146, kDataH = kBottom - kTop - kLowH - kG, kLowY = kTop + kDataH + kG, kPowerW = 178;
constexpr int kPad = 18, kDataW = kRightW - 2 - 2 * kPad, kTitle = 28;

ui::StatusBar bar;
ui::StateBox box;

/// A name with its reading under it.
struct Stat {
    lv_obj_t* value = nullptr;
    void build(lv_obj_t* scr, int x, int y, const char* name) {
        onBaseline(label(scr, font::title(), muted(), name), x, y);
        onBaseline(value = label(scr, font::heading(), ink(), "–"), x, y + 28);
    }
} on, speed, up, obstructed;

lv_obj_t* arrow;  // before the speed: this is what's coming down
lv_obj_t *dataBody, *used, *limit, *usageAge, *ended, *meter, *chart, *from, *highest, *resets;
lv_obj_t *watts, *wattsUnit, *wattsAvg, *wattsRange, *since;
struct Row {
    lv_obj_t *cause, *how;
};
std::array<Row, 3> drops;

// ---- The data used each day: a bar a day, with room for the days still to come

std::vector<float> days;
int length = 0;
double high = 0;

void drawDays(lv_event_t* e) {
    if (days.empty() || high <= 0 || length <= 0) return;
    lv_obj_t* o = lv_event_get_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = dusk();
    d.bg_opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);  // faded with its card
    for (size_t i = 0; i < days.size() && int(i) < length; i++) {
        if (days[i] <= 0) continue;
        const int bh = std::max(2, int(days[i] / high * h + 0.5));
        const int x = a.x1 + int(i) * w / length + 1, next = a.x1 + int(i + 1) * w / length;
        const lv_area_t r{x, a.y2 - bh + 1, next - 3, a.y2};
        lv_draw_rect(lv_event_get_layer(e), &d, &r);
    }
}

/// Puts `after` just right of `first`, on its baseline.
void beside(lv_obj_t* first, lv_obj_t* after, int gap, int baseline) {
    lv_obj_update_layout(first);
    onBaseline(after, lv_obj_get_x(first) + lv_obj_get_width(first) + gap, baseline);
}

lv_obj_t* rightEnd(lv_obj_t* parent, const lv_font_t* f, int right, int baseline) {
    lv_obj_t* l = label(parent, f, muted());
    ui::endsAt(l, right, baseline);
    return l;
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBackTap) {
    back = std::move(onBackTap);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Space Beam", dusk(), [](lv_event_t*) {
        if (back) back();
    });
    box.build(scr, kM, kTop, kLeftW, {icon::starlink, "Space Beam", dusk(), duskPressed(), dusk(), true});
    on.build(scr, 20, 225, "On for"), speed.build(scr, 166, 225, "Using");
    onBaseline(arrow = label(scr, font::icon(), ink(), icon::down), 165, 225 + 28 + 1);
    up.build(scr, 20, 297, "Up"), obstructed.build(scr, 166, 297, "Obstructed");

    lv_obj_t* data = ui::panel(scr, kRightX, kTop, kRightW, kDataH);
    onBaseline(label(data, font::title(), muted(), "Data"), kPad, kTitle);
    ended = ui::plain(data);
    lv_obj_set_pos(ended, 64, 0);
    lv_obj_set_size(ended, 160, 40);
    onBaseline(label(ended, font::icon(), rust(), icon::warning), 0, kTitle + 3);
    onBaseline(label(ended, font::detail(), rust(), "Sign-in expired"), 23, kTitle);
    usageAge = rightEnd(data, font::detail(), kPad + kDataW, kTitle);
    ui::rect(data, kPad, 108, kDataW, size::meterHeight, track(), size::meterHeight / 2);
    dataBody = ui::plain(data);
    lv_obj_set_size(dataBody, kRightW - 2, kDataH - 2);
    onBaseline(used = label(dataBody, font::value(), ink(), "–"), kPad - 1, 85);
    limit = label(dataBody, font::heading(), muted());
    meter = ui::rect(dataBody, kPad, 108, 0, size::meterHeight, dusk(), size::meterHeight / 2);
    chart = ui::plain(dataBody);
    lv_obj_set_pos(chart, kPad, 134);
    lv_obj_set_size(chart, kDataW, 91);
    lv_obj_add_event_cb(chart, drawDays, LV_EVENT_DRAW_MAIN, nullptr);
    onBaseline(from = label(dataBody, font::detail(), muted()), kPad, 248);
    highest = label(dataBody, font::detail(), muted());
    lv_obj_set_width(highest, kDataW);
    lv_obj_set_style_text_align(highest, LV_TEXT_ALIGN_CENTER, 0);
    onBaseline(highest, kPad, 248);
    resets = rightEnd(dataBody, font::detail(), kPad + kDataW, 248);

    lv_obj_t* power = ui::panel(scr, kRightX, kLowY, kPowerW, kLowH);
    onBaseline(label(power, font::title(), muted(), "Power"), kPad, kTitle);
    wattsAvg = rightEnd(power, font::detail(), kPowerW - 2 - kPad, kTitle);
    onBaseline(watts = label(power, font::value(), ink(), "–"), kPad - 1, 82);
    wattsUnit = label(power, font::body(), muted());
    onBaseline(wattsRange = label(power, font::detail(), muted()), kPad, 126);

    constexpr int dropW = kRightW - kPowerW - kG;
    lv_obj_t* lost = ui::panel(scr, kRightX + kPowerW + kG, kLowY, dropW, kLowH);
    onBaseline(label(lost, font::title(), muted(), "Dropouts"), kPad, kTitle);
    since = rightEnd(lost, font::detail(), dropW - 2 - kPad, kTitle);
    for (size_t i = 0; i < drops.size(); i++) {
        const int y = 58 + int(i) * 32;
        onBaseline(drops[i].cause = label(lost, font::title(), ink()), kPad, y);
        drops[i].how = rightEnd(lost, font::detail(), dropW - 2 - kPad, y);
    }
}

void apply(const SpaceBeamPage& p, const ui::Status& s) {
    bar.apply(s);
    box.apply(p.state);
    text(on.value, p.on), text(speed.value, p.speed), text(up.value, p.up), text(obstructed.value, p.obstructed);

    const bool moving = p.speed != "–";
    ui::shown(arrow, moving);
    if (const int x = moving ? 187 : 166; lv_obj_get_x(speed.value) != x) lv_obj_set_x(speed.value, x);

    const bool known = !p.days.empty();
    ui::shown(ended, p.signInEnded);
    text(usageAge, p.usageAge);
    ui::faded(dataBody, p.usageOld);
    text(used, p.used), text(limit, p.limit);
    beside(used, limit, 8, 85);
    if (const int w = kDataW * p.pct / 100; lv_obj_get_style_width(meter, LV_PART_MAIN) != w)
        lv_obj_set_width(meter, w);
    for (lv_obj_t* o : {chart, from, highest, resets}) ui::shown(o, known);
    text(from, p.from), text(highest, p.highest), text(resets, p.resets);
    if (p.days != days || p.length != length) {
        days = p.days, length = p.length, high = p.high;
        lv_obj_invalidate(chart);
    }

    text(watts, p.watts), text(wattsUnit, p.wattsUnit);
    beside(watts, wattsUnit, 5, 82);
    text(wattsAvg, p.wattsAvg), text(wattsRange, p.wattsRange);
    text(since, p.since);
    for (size_t i = 0; i < drops.size(); i++) {
        const bool has = i < p.drops.size();
        text(drops[i].cause, has ? p.drops[i].cause : ""), text(drops[i].how, has ? p.drops[i].how : "");
    }
}

}  // namespace hub::beampage
