#include "dashboard_page.h"

#include "theme.h"

namespace hub::page {

namespace {
using namespace theme;
using ui::Card;

ui::StatusBar bar;
Card battery, inside, solar, heater, fridge, propane, starlink, air;
Card fan, insideWithAir;  // in place of air and inside when the van has the fan
std::function<void()> heaterTap, bellTap, levelTap, fanTap;

/// Tapping the card opens its page.
void opens(Card& c, std::function<void()>& tap) {
    lv_obj_t* o = c.obj();
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(o, cardEdge(), LV_STATE_PRESSED);  // under the finger at once; no press-in on cards
    lv_obj_add_event_cb(o, [](lv_event_t* e) {
        if (auto& f = *static_cast<std::function<void()>*>(lv_event_get_user_data(e))) f();
    }, LV_EVENT_CLICKED, &tap);
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onHeaterTap, std::function<void()> onBellTap,
           std::function<void()> onLevelTap, std::function<void()> onFanTap) {
    heaterTap = std::move(onHeaterTap);
    bellTap = std::move(onBellTap);
    levelTap = std::move(onLevelTap);
    fanTap = std::move(onFanTap);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, nullptr, {}, nullptr, [](lv_event_t*) { if (bellTap) bellTap(); },
              [](lv_event_t*) { if (levelTap) levelTap(); });

    // Left: the two biggest numbers. Right: two columns of three. Every gap and margin from the tokens.
    constexpr int m = size::screenMargin, g = size::cardGap, top = ui::kTop, bottom = 480 - g;
    constexpr int leftW = 300, batteryH = 240;
    battery.build(scr, m, top, leftW, batteryH,
                  {icon::battery, "BATTERY", forest(), Card::Size::hero, true, true, {10, false}, false, true});
    inside.build(scr, m, top + batteryH + g, leftW, bottom - (top + batteryH + g),
                 {icon::inside, "INSIDE", apricot(), Card::Size::hero, false, true, {6, false}});
    insideWithAir.build(scr, m, top + batteryH + g, leftW, bottom - (top + batteryH + g),
                        {icon::inside, "INSIDE", apricot(), Card::Size::hero, false, true, {6, false}, false, true});

    constexpr int x0 = m + leftW + g, colW = (800 - m - x0 - g) / 2, x1 = x0 + colW + g;
    constexpr int rowH = (bottom - top - 2 * g) / 3;
    auto rowY = [&](int r) { return top + r * (rowH + g); };
    solar.build(scr, x0, rowY(0), colW, rowH, {icon::solar, "SOLAR", mustard(), Card::Size::tile, false, true, {50, true}});
    heater.build(scr, x1, rowY(0), colW, rowH, {icon::heater, "HEATER", apricot(), Card::Size::tile, false, false, {}, true});
    fridge.build(scr, x0, rowY(1), colW, rowH, {icon::fridge, "FRIDGE", glacier(), Card::Size::tile, false, true, {40, false}});
    propane.build(scr, x1, rowY(1), colW, rowH, {icon::propane, "PROPANE", teak(), Card::Size::tile, true});
    starlink.build(scr, x0, rowY(2), colW, rowH, {icon::starlink, "SPACE BEAM", dusk()});
    air.build(scr, x1, rowY(2), colW, rowH, {icon::air, "AIR", muted(), Card::Size::tile, false, true, {300, false}});

    fan.build(scr, x1, rowY(2), colW, rowH, {icon::fan, "FAN", teal(), Card::Size::tile, false, true, {100, true, true}, true});
    opens(heater, heaterTap);
    opens(fan, fanTap);
}

void apply(const Dashboard& d, const ui::Status& s) {
    bar.apply(s);
    battery.apply(d.battery, &d.day.battery);
    ui::shown(inside.obj(), !d.hasFan), ui::shown(insideWithAir.obj(), d.hasFan);
    ui::shown(air.obj(), !d.hasFan), ui::shown(fan.obj(), d.hasFan);
    (d.hasFan ? insideWithAir : inside).apply(d.inside, &d.day.inside);
    solar.apply(d.solar, &d.day.solar);
    heater.apply(d.heater);
    fridge.apply(d.fridge, &d.day.fridge);
    propane.apply(d.propane);
    starlink.apply(d.starlink);
    if (d.hasFan) fan.apply(d.fan, &d.day.fan);
    else air.apply(d.air, &d.day.air);
}

}  // namespace hub::page
