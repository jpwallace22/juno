#include "fan_page_view.h"

#include <algorithm>
#include <array>

#include "roof_fan.h"
#include "theme.h"
#include "uptime.h"

namespace hub::fanpage {

namespace {
using namespace theme;
using fan::Mode;
using fan::Request;
using ui::text;

std::function<void()> back;
std::optional<fan::View> seen;  // the fan as last read
Millis seenAt = 0;
Series seenDay;
FanControls controls;

// The heater page's frame: what it's doing on the left, the controls on the right in four rows.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX, kHalfW = (kRightW - kG) / 2;
constexpr int kModeH = 78, kSpeedH = 116, kPairH = 78;
constexpr int kSpeedY = kTop + kModeH + kG, kPairY = kSpeedY + kSpeedH + kG, kStepY = kPairY + kPairH + kG;
constexpr lv_opa_t kDim = LV_OPA_30 + 13;  // 35 %: a control that does nothing in this mode

ui::StatusBar bar;
ui::Freshness fresh;
ui::Sparkline spark;
lv_obj_t *hero, *heroWord, *readings, *lid, *note, *watts, *timerLeft, *speedValue, *slider, *airPanel, *lidPanel,
    *setPanel, *timerPanel, *setValue, *timerValue;
int sliderSpeed = 0;      // as drawn
bool sliderLive = false;  // teal: Manual

void render();

void send(const Request& q) {
    seen = rooffan::ask(q), seenAt = nowMs();
    render();
}

// ---- A choice: a pill behind the chosen one, sliding between them (as the heater's mode switch).

template <int N>
struct Choice {
    lv_obj_t* pill = nullptr;
    std::array<lv_obj_t*, N> buttons{};
    std::array<int, N> x{};
    int at = -1;
    bool strong = false;  // teal with dark text; else a quiet fill

    void labels(int pillX) {  // the one under the pill is dark: they swap as it passes, not when tapped
        for (int i = 0; i < N; i++) {
            const bool under = at >= 0 && std::abs(pillX - x[i]) <= (N > 1 ? x[1] - x[0] : 0) / 2;
            ui::textColour(lv_obj_get_child(buttons[i], 0), strong && under ? background() : ink());
        }
    }
    void build(lv_obj_t* panel, int w, int h, bool isStrong, const std::array<const char*, N>& names, lv_event_cb_t onTap) {
        strong = isStrong;
        const int seg = (w - 2 - 12 - (N - 1) * 6) / N, sh = h - 2 - 12;
        auto part = [&](int left) {
            lv_obj_t* o = lv_obj_create(panel);
            lv_obj_remove_style_all(o);
            lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_pos(o, left, 6);
            lv_obj_set_size(o, seg, sh);
            lv_obj_set_style_radius(o, size::cardRadius - 5, 0);
            return o;
        };
        pill = part(6);
        lv_obj_clear_flag(pill, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(pill, strong ? teal() : muted(), 0);
        lv_obj_set_style_bg_opa(pill, strong ? LV_OPA_COVER : LV_OPA_30, 0);
        lv_obj_add_flag(pill, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < N; i++) {
            x[i] = 6 + i * (seg + 6);
            lv_obj_t* b = buttons[i] = part(x[i]);
            lv_obj_set_style_bg_color(b, cardEdge(), 0);
            lv_obj_set_style_bg_opa(b, LV_OPA_50, LV_STATE_PRESSED);
            ui::pressable(b);
            lv_obj_add_event_cb(b, onTap, LV_EVENT_CLICKED, (void*)intptr_t(i));
            lv_obj_center(ui::label(b, strong ? font::heading() : font::body(), ink(), names[i]));
        }
    }
    void set(int i) {  // -1: none
        if (i == at) return;
        const bool first = at < 0;
        at = i;
        ui::shown(pill, i >= 0);
        lv_anim_delete(pill, nullptr);
        if (i < 0 || first) {
            if (i >= 0) lv_obj_set_x(pill, x[i]);
            return labels(i < 0 ? 0 : x[i]);
        }
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, pill);
        lv_anim_set_user_data(&a, this);
        lv_anim_set_values(&a, lv_obj_get_x(pill), x[i]);
        lv_anim_set_duration(&a, 180);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_set_custom_exec_cb(&a, [](lv_anim_t* an, int32_t v) {
            auto* self = static_cast<Choice*>(lv_anim_get_user_data(an));
            lv_obj_set_x(self->pill, v);
            self->labels(v);
        });
        lv_anim_start(&a);
    }
};
Choice<4> modes;
Choice<2> air, lids;

// ---- Taps

bool ready() { return seen && seen->known; }
int tag(lv_event_t* e) { return int(intptr_t(lv_event_get_user_data(e))); }

void onMode(lv_event_t* e) {
    if (!ready()) return;
    controls.drop();
    Request q;
    q.mode = Mode(tag(e));
    send(q);
}

void onAir(lv_event_t* e) {
    if (!ready()) return;
    Request q;
    q.airOut = tag(e) == 0;
    send(q);
}

void onLid(lv_event_t* e) {
    if (!ready()) return;
    Request q;
    q.lidOpen = tag(e) == 0;
    send(q);
}

void onSet(int by, bool, bool) {
    if (!ready()) return;
    controls.stepSet(by, *seen);
    render();
}

void onTimer(int by, bool big, bool) {
    if (!ready()) return;
    controls.stepTimer(by > 0, *seen, big);
    render();
}

/// A - or + let go: after a tap, or after holding it.
void onStepped(lv_event_t*) {
    if (!ready()) return;
    if (const auto q = controls.steps()) send(*q);
}

void onSlider(lv_event_t* e) {
    if (!ready() || seen->mode == Mode::automatic) return;
    if (lv_event_get_code(e) == LV_EVENT_PRESSING) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_area_t a;
        lv_obj_get_coords(slider, &a);
        const int s = std::clamp(int(p.x - a.x1) * 10 / int(lv_area_get_width(&a)) + 1, 1, 10);
        if (controls.over(*seen).speed == s && controls.over(*seen).mode == Mode::manual) return controls.drag(s);
        controls.drag(s);
        render();
    } else if (const auto q = controls.release()) {
        send(*q);
    }
}

/// The slider's fill: a pill from the left, a tenth of the track per speed, with a grip at its end. Cut to its
/// width, so a short one keeps the track's rounded end.
void drawSlider(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t t;
    lv_obj_get_coords(slider, &t);
    const int w = lv_area_get_width(&t), h = lv_area_get_height(&t);
    const int fw = w * (sliderSpeed ? sliderSpeed * 10 : 7) / 100;
    const lv_area_t old = layer->_clip_area;
    const lv_area_t clip = {std::max(old.x1, t.x1), std::max(old.y1, t.y1), std::min<int32_t>(old.x2, t.x1 + fw - 1),
                            std::min(old.y2, t.y2)};
    if (clip.x1 > clip.x2 || clip.y1 > clip.y2) return;
    layer->_clip_area = clip;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = h / 2;
    d.bg_color = sliderLive ? teal() : muted();
    d.bg_opa = sliderLive ? LV_OPA_COVER : LV_OPA_30;
    const lv_area_t fill = {t.x1, t.y1, t.x1 + std::max(fw, h) - 1, t.y2};
    lv_draw_rect(layer, &d, &fill);
    if (!seen || seen->mode != Mode::automatic) {
        d.radius = 3;
        d.bg_color = background(), d.bg_opa = 115;  // 45 %
        const int gx = t.x1 + fw - 16, gy = t.y1 + (h - 28) / 2;
        const lv_area_t grip = {gx, gy, gx + 5, gy + 27};
        lv_draw_rect(layer, &d, &grip);
    }
    layer->_clip_area = old;
}

// ---- Building

lv_obj_t* centred(lv_obj_t* parent, const lv_font_t* f, lv_color_t c, const char* s, int w, int baseline) {
    lv_obj_t* l = ui::label(parent, f, c, s);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    ui::onBaseline(l, 0, baseline);
    return l;
}

lv_obj_t* rightOf(lv_obj_t* parent, const lv_font_t* f, lv_color_t c, int x, int w, int baseline) {
    lv_obj_t* l = ui::label(parent, f, c, "");
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    ui::onBaseline(l, x, baseline);
    return l;
}

/// -, a title over a value, +. Hold one down to go quickly.
lv_obj_t* stepper(lv_obj_t* scr, int x, const char* title, Hold::Kind kind, ui::OnStep onStep, lv_obj_t*& value) {
    constexpr int h = kBottom - kStepY, key = size::touchTarget;
    lv_obj_t* p = ui::panel(scr, x, kStepY, kHalfW, h);
    for (int side : {-1, 1}) {
        lv_obj_t* b = lv_obj_create(p);
        lv_obj_remove_style_all(b);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(b, side < 0 ? 12 : kHalfW - 2 - 12 - key, (h - 2 - key) / 2);
        lv_obj_set_size(b, key, key);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(b, cardEdge(), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
        ui::pressable(b);
        ui::stepButton(b, kind, side, onStep);
        lv_obj_add_event_cb(b, onStepped, LV_EVENT_RELEASED, nullptr);  // after stepButton's own: the tap's step is in
        lv_obj_add_event_cb(b, onStepped, LV_EVENT_PRESS_LOST, nullptr);
        lv_obj_center(ui::label(b, font::iconLarge(), ink(), side < 0 ? icon::minus : icon::plus));
    }
    centred(p, font::title(), muted(), title, kHalfW - 2, h / 2 - 11);
    value = centred(p, font::heading(), ink(), "–", kHalfW - 2, h / 2 + 17);
    return p;
}

/// Dimmed and dead when it does nothing in this mode.
void enabled(lv_obj_t* panel, bool on) {
    if (lv_obj_get_style_opa(panel, LV_PART_MAIN) != (on ? LV_OPA_COVER : kDim)) lv_obj_set_style_opa(panel, on ? LV_OPA_COVER : kDim, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(panel); i++) {
        lv_obj_t* c = lv_obj_get_child(panel, i);
        if (lv_obj_has_state(c, LV_STATE_DISABLED) == on) {
            if (on) lv_obj_remove_state(c, LV_STATE_DISABLED);
            else lv_obj_add_state(c, LV_STATE_DISABLED);  // no clicks
        }
    }
}

/// A step's value: smaller when it's long ("1h 40m"), to stay clear of the buttons.
void stepValue(lv_obj_t* l, const std::string& s) {
    const lv_font_t* f = s.size() > 4 ? font::body() : font::heading();
    if (lv_obj_get_style_text_font(l, LV_PART_MAIN) != f) {
        lv_obj_set_style_text_font(l, f, 0);
        ui::onBaseline(l, 0, (kBottom - kStepY) / 2 + 17);
    }
    text(l, s);
}

void render() {
    const Millis now = nowMs();
    std::optional<fan::View> v = seen;
    if (v) v = controls.over(*v);
    const FanPage p = makeFanPage(v, seenAt, now, seenDay);
    fresh.apply(p.known, p.stale, p.age);
    text(hero, p.hero);
    ui::textColour(hero, p.known ? ink() : muted());
    const lv_opa_t opa = p.stale ? LV_OPA_50 : LV_OPA_COVER;
    if (lv_obj_get_style_text_opa(hero, LV_PART_MAIN) != opa) lv_obj_set_style_text_opa(hero, opa, 0);
    text(heroWord, p.heroWord);
    text(readings, p.readings), text(lid, p.lid), text(note, p.note);
    ui::shown(readings, p.note.empty()), ui::shown(lid, p.note.empty()), ui::shown(note, !p.note.empty());
    spark.set(p.day);
    text(watts, p.watts), text(timerLeft, p.timerLeft);

    modes.set(p.known ? int(p.mode) : -1);
    text(speedValue, p.known ? std::to_string(p.speed) : "–");
    ui::textColour(speedValue, p.speed ? ink() : muted());
    const bool live = p.known && p.mode == Mode::manual;
    static Mode drawn = Mode::off;  // Auto has no grip
    if (sliderSpeed != p.speed || sliderLive != live || drawn != p.mode) {
        sliderSpeed = p.speed, sliderLive = live, drawn = p.mode;
        lv_obj_invalidate(slider);
    }
    air.set(p.canAir ? (p.airOut ? 0 : 1) : -1);
    lids.set(p.known ? (p.lidOpen ? 0 : 1) : -1);
    enabled(airPanel, p.canAir), enabled(lidPanel, p.canLid), enabled(setPanel, p.canSet), enabled(timerPanel, p.canTimer);
    stepValue(setValue, p.set), stepValue(timerValue, p.timer);
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBackTap) {
    back = std::move(onBackTap);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Fan", teal(), [](lv_event_t*) { if (back) back(); });

    lv_obj_t* left = ui::edgedPanel(scr, kM, kTop, kLeftW, kBottom - kTop, teal());
    constexpr int padL = size::accentEdge + 18, innerW = kLeftW - padL - 18 - 2;
    ui::onBaseline(ui::label(left, font::icon(), teal(), icon::fan), padL - 2, 31);
    ui::onBaseline(ui::label(left, font::title(), teal(), "FAN"), padL + 22, 28);
    fresh.build(left, 18, 28, teal());
    hero = ui::label(left, font::hero(), ink(), "–");
    ui::onBaseline(hero, padL - 3, 124);
    heroWord = ui::label(left, font::body(), muted(), "");
    ui::onBaseline(heroWord, padL, 162);
    readings = ui::label(left, font::detail(), muted(), "");
    ui::onBaseline(readings, padL, 208);
    lid = rightOf(left, font::detail(), muted(), padL, innerW, 208);
    note = ui::label(left, font::detail(), rust(), "");
    ui::onBaseline(note, padL, 208);
    spark.build(left, padL, 236, innerW, 60, teal(), {100, true, true});
    ui::onBaseline(ui::label(left, font::detail(), muted(), "Speed"), padL, 316);
    lv_label_set_text(rightOf(left, font::detail(), muted(), padL, innerW, 316), "24 h");
    lv_obj_t* rule = lv_obj_create(left);
    lv_obj_remove_style_all(rule);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(rule, padL, 345);
    lv_obj_set_size(rule, innerW, 1);
    lv_obj_set_style_bg_color(rule, cardEdge(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    watts = ui::label(left, font::heading(), ink(), "");
    ui::onBaseline(watts, padL, 395);
    timerLeft = rightOf(left, font::body(), teal(), padL, innerW, 395);

    modes.build(ui::panel(scr, kRightX, kTop, kRightW, kModeH), kRightW, kModeH, true, {"Off", "Vent", "Auto", "Manual"}, onMode);

    lv_obj_t* sp = ui::panel(scr, kRightX, kSpeedY, kRightW, kSpeedH);
    ui::onBaseline(ui::label(sp, font::title(), muted(), "SPEED"), 16, 29);
    speedValue = rightOf(sp, font::heading(), ink(), 16, kRightW - 2 - 32, 32);
    slider = lv_obj_create(sp);
    lv_obj_remove_style_all(slider);
    lv_obj_clear_flag(slider, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(slider, 16, kSpeedH - 2 - 14 - 56);
    lv_obj_set_size(slider, kRightW - 2 - 32, 56);
    lv_obj_set_style_radius(slider, 28, 0);
    lv_obj_set_style_bg_color(slider, track(), 0);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(slider, drawSlider, LV_EVENT_DRAW_MAIN_END, nullptr);
    for (lv_event_code_t c : {LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) lv_obj_add_event_cb(slider, onSlider, c, nullptr);

    airPanel = ui::panel(scr, kRightX, kPairY, kHalfW, kPairH);
    air.build(airPanel, kHalfW, kPairH, false, {"Air out", "Air in"}, onAir);
    lidPanel = ui::panel(scr, kRightX + kHalfW + kG, kPairY, kHalfW, kPairH);
    lids.build(lidPanel, kHalfW, kPairH, false, {"Lid open", "Closed"}, onLid);
    setPanel = stepper(scr, kRightX, "SET", Hold::Kind::degrees, onSet, setValue);
    timerPanel = stepper(scr, kRightX + kHalfW + kG, "TIMER", Hold::Kind::timer, onTimer, timerValue);
}

void apply(const std::optional<fan::View>& v, Millis at, const Series& day, const ui::Status& s, Millis now) {
    bar.apply(s);
    const Mode was = seen ? seen->mode : Mode::off;
    seen = v, seenAt = at, seenDay = day;
    if (!ready() || seen->mode != was) ui::letGo();  // the button held down is another mode's now
    if (!ui::holding())
        if (const auto q = controls.steps(); q && ready()) return send(*q);  // its button stopped meaning anything
    render();
}

void reset() { ui::letGo(), controls.drop(); }

}  // namespace hub::fanpage
