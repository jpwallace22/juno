#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "theme.h"
#include "uptime.h"

namespace hub::ui {

using namespace theme;

// ---- Helpers

lv_obj_t* plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);  // taps pass through to the card or button below
    return o;
}

lv_obj_t* rect(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t c, int radius) {
    lv_obj_t* o = plain(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

namespace {
/// A row that sizes to its content, for things placed by their right edge (the dot and age).
lv_obj_t* row(lv_obj_t* parent, int gap) {
    lv_obj_t* r = plain(parent);
    lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, gap, 0);
    return r;
}

// The dot, age and chevron: this tall, from 17 px above the title's baseline, centres them on its capitals.
constexpr int kDotRow = 25;

/// The big sizes sit closer together than the font's own spacing.
int tightness(const lv_font_t* f) {
    return f == font::display() ? -6 : f == font::hero() ? -3 : f == font::value() || f == font::word() ? -1 : 0;
}
}  // namespace

lv_obj_t* panel(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = rect(parent, x, y, w, h, card(), size::cardRadius);
    lv_obj_set_style_border_color(o, cardEdge(), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t colour, const char* s) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, colour, 0);
    if (const int t = tightness(font)) lv_obj_set_style_text_letter_space(l, t, 0);
    lv_label_set_text(l, s);
    return l;
}

void onBaseline(lv_obj_t* l, int x, int baseline) {
    const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
    lv_obj_set_pos(l, x, baseline - (f->line_height - f->base_line));
}

void endsAt(lv_obj_t* l, int right, int baseline) {
    constexpr int w = 260;
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    onBaseline(l, right - w, baseline);
}

void text(lv_obj_t* l, const std::string& s) {
    if (strcmp(lv_label_get_text(l), s.c_str())) lv_label_set_text(l, s.c_str());
}

void textColour(lv_obj_t* o, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_text_color(o, LV_PART_MAIN), c)) lv_obj_set_style_text_color(o, c, 0);
}

void bgColour(lv_obj_t* o, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}

void borderColour(lv_obj_t* o, lv_color_t c) {
    if (!lv_color_eq(lv_obj_get_style_border_color(o, LV_PART_MAIN), c)) lv_obj_set_style_border_color(o, c, 0);
}

void faded(lv_obj_t* o, bool on) {
    const lv_opa_t opa = on ? LV_OPA_60 : LV_OPA_COVER;
    if (lv_obj_get_style_opa(o, LV_PART_MAIN) != opa) lv_obj_set_style_opa(o, opa, 0);
}

void fillFaded(lv_obj_t* o, bool on) {
    const lv_opa_t opa = on ? LV_OPA_60 : LV_OPA_COVER;
    if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) != opa) lv_obj_set_style_bg_opa(o, opa, 0);
}

void shown(lv_obj_t* o, bool on) {
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void pressable(lv_obj_t* o, int shrink) {
    static const lv_style_prop_t props[] = {LV_STYLE_TRANSFORM_WIDTH, LV_STYLE_TRANSFORM_HEIGHT, LV_STYLE_PROP_INV};
    static lv_style_transition_dsc_t ease;
    static bool ready = false;
    if (!ready) lv_style_transition_dsc_init(&ease, props, lv_anim_path_ease_out, 80, 0, nullptr), ready = true;
    lv_obj_set_style_transition(o, &ease, LV_STATE_DEFAULT);
    lv_obj_set_style_transition(o, &ease, LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(o, -shrink, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(o, -shrink, LV_STATE_PRESSED);
}

namespace {
struct Stepping {
    Hold hold;
    OnStep onStep = nullptr;
    int by = 0;
} stepping;  // one finger, one button
}  // namespace

void stepButton(lv_obj_t* b, Hold::Kind kind, int by, OnStep onStep) {
    lv_obj_clear_flag(b, LV_OBJ_FLAG_PRESS_LOCK);  // sliding off it lets go
    lv_obj_set_user_data(b, (void*)onStep);
    lv_obj_add_event_cb(
        b,
        [](lv_event_t* e) {
            const int tag = int(intptr_t(lv_event_get_user_data(e)));  // the kind, signed by the direction
            stepping.onStep = OnStep(lv_obj_get_user_data(lv_event_get_target_obj(e))), stepping.by = tag > 0 ? 1 : -1;
            stepping.hold.press(Hold::Kind(std::abs(tag) - 1), nowMs());
        },
        LV_EVENT_PRESSED, (void*)intptr_t(by * (int(kind) + 1)));
    lv_obj_add_event_cb(
        b,
        [](lv_event_t*) {
            if (const auto s = stepping.hold.held(nowMs()); s.now) stepping.onStep(stepping.by, s.big, true);
        },
        LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(
        b,
        [](lv_event_t*) {
            if (stepping.hold.release()) stepping.onStep(stepping.by, false, false);
        },
        LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(b, [](lv_event_t*) { letGo(); }, LV_EVENT_PRESS_LOST, nullptr);
}

bool holding() { return stepping.hold.down(); }
void letGo() { stepping.hold.release(); }

void statusDot(lv_obj_t* dot, lv_color_t colour, bool live) {
    bgColour(dot, colour);
    if (!lv_color_eq(lv_obj_get_style_border_color(dot, LV_PART_MAIN), colour))
        lv_obj_set_style_border_color(dot, colour, 0);
    const lv_opa_t fill = live ? LV_OPA_COVER : LV_OPA_TRANSP;
    if (lv_obj_get_style_bg_opa(dot, LV_PART_MAIN) != fill) lv_obj_set_style_bg_opa(dot, fill, 0);
    if (lv_obj_get_style_border_width(dot, LV_PART_MAIN) != 2) {
        lv_obj_set_style_border_width(dot, 2, 0);  // the outline (under a fill, the same colour)
        lv_obj_set_style_border_opa(dot, LV_OPA_COVER, 0);
    }
}

lv_color_t deviceColour(const std::string& id) {
    if (id == "battery" || id == "hub") return forest();
    if (id == "solar") return mustard();
    if (id == "heater") return apricot();
    if (id == "fridge") return glacier();
    if (id == "propane") return teak();
    if (id == "starlink") return dusk();
    if (id == "fan") return teal();
    return muted();  // air
}

lv_color_t toneFill(Tone t, lv_color_t own) {
    return t == Tone::warn ? lowFill() : t == Tone::bad ? criticalFill() : own;
}
lv_color_t toneColour(Tone t) { return t == Tone::warn ? mustard() : t == Tone::bad ? rust() : ink(); }

// ---- A finger on a graph

/// The line, dot and pill: one set for every page, on LVGL's top layer. In the page itself they'd need bringing to the front, and
/// that redraws the whole screen.
struct Mark {
    static constexpr int kPillH = 28, kAbove = 4, kDot = 12, kPad = 13, kGap = 7;
    static constexpr uint32_t kStaysMs = 5000;
    GraphTouch* on = nullptr;
    int at = -1;
    lv_obj_t *rule = nullptr, *dot = nullptr, *pill = nullptr, *value = nullptr, *when = nullptr;
    lv_timer_t* gone = nullptr;

    void build() {
        if (pill) return;
        lv_obj_t* screen = lv_layer_top();
        rule = rect(screen, 0, 0, 2, 0, ink(), 1);
        dot = rect(screen, 0, 0, kDot, kDot, ink(), LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_color(dot, ink(), 0);
        lv_obj_set_style_border_width(dot, 2, 0);
        pill = rect(screen, 0, 0, 0, kPillH, cardEdge(), kPillH / 2);
        onBaseline(value = label(pill, font::body(), ink()), kPad, 20);
        when = label(pill, font::detail(), muted());
        for (lv_obj_t* o : {rule, dot, pill}) shown(o, false);
        gone = lv_timer_create([](lv_timer_t*) { GraphTouch::clear(); }, kStaysMs, nullptr);
        lv_timer_pause(gone);
        // A touch on anything but the marked graph: LVGL tells the input device about each one first.
        if (lv_indev_t* finger = lv_indev_get_next(nullptr))
            lv_indev_add_event_cb(
                finger,
                [](lv_event_t* e) {
                    auto* m = static_cast<Mark*>(lv_event_get_user_data(e));
                    if (m->on && lv_event_get_param(e) != m->on->area_) GraphTouch::clear();
                },
                LV_EVENT_PRESSED, this);
    }
};
namespace {
Mark mark;
}

void GraphTouch::build(lv_obj_t* area, Graph g) {
    area_ = area, graph_ = std::move(g);
    mark.build();
    lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(
        area,
        [](lv_event_t* e) {
            auto* self = static_cast<GraphTouch*>(lv_event_get_user_data(e));
            switch (lv_event_get_code(e)) {
                case LV_EVENT_PRESSED: lv_timer_pause(mark.gone), self->follow(); break;
                case LV_EVENT_PRESSING:
                    if (mark.on == self) self->follow();
                    break;
                case LV_EVENT_RELEASED:
                case LV_EVENT_PRESS_LOST:
                    if (mark.on == self) lv_timer_reset(mark.gone), lv_timer_resume(mark.gone);
                    break;
                default: break;
            }
        },
        LV_EVENT_ALL, this);
}

int GraphTouch::at() const { return mark.on == this ? mark.at : -1; }

void GraphTouch::follow() {
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_area_t a;
    lv_obj_get_coords(graph_.obj, &a);
    const int i = graph_.at(double(p.x - a.x1) / std::max<int>(1, lv_area_get_width(&a) - 1));
    if (i < 0 || i == at()) return;
    const bool first = mark.on != this;
    mark.on = this, mark.at = i;
    if (first && graph_.marked) graph_.marked(true);
    place(i);
}

void GraphTouch::place(int i) {
    lv_obj_update_layout(graph_.obj);
    lv_area_t a;
    lv_obj_get_coords(graph_.obj, &a);
    const Point p = graph_.point(i);
    lv_obj_set_pos(mark.rule, a.x1 + p.x - 1, a.y1 - Mark::kAbove);
    lv_obj_set_height(mark.rule, p.foot + Mark::kAbove);
    shown(mark.rule, true);
    shown(mark.dot, p.dot.has_value());
    if (p.dot) {
        bgColour(mark.dot, graph_.colour);
        lv_obj_set_pos(mark.dot, a.x1 + p.x - Mark::kDot / 2, a.y1 + *p.dot - Mark::kDot / 2);
    }
    text(mark.value, p.value), text(mark.when, p.when);
    lv_obj_update_layout(mark.pill);
    int w = Mark::kPad + lv_obj_get_width(mark.value) + Mark::kPad;
    if (!p.when.empty()) {
        onBaseline(mark.when, w - Mark::kPad + Mark::kGap, 20);
        w += Mark::kGap + lv_obj_get_width(mark.when);
    }
    lv_obj_set_width(mark.pill, w);
    lv_obj_set_pos(mark.pill, std::clamp<int>(a.x1 + p.x - w / 2, a.x1, std::max<int>(a.x1, a.x2 + 1 - w)),
                   a.y1 - Mark::kAbove - Mark::kPillH);
    shown(mark.pill, true);
}

void GraphTouch::refresh() {
    if (at() < 0) return;
    if (graph_.at(0) < 0) clear();
    else place(at());
}

void GraphTouch::clear() {
    if (!mark.on) return;
    GraphTouch* was = mark.on;
    mark.on = nullptr, mark.at = -1;
    lv_timer_pause(mark.gone);
    for (lv_obj_t* o : {mark.rule, mark.dot, mark.pill}) shown(o, false);
    if (was->graph_.marked) was->graph_.marked(false);
}

// ---- The graphs

/// The line being drawn, for every graph: they're drawn one at a time, and LVGL copies the points before lv_draw_line returns
/// (test_graphs_drawn_together_keep_their_own_lines). In LVGL's memory, so PSRAM. A step takes two points.
static constexpr size_t kLinePoints = 2 * 48;
static lv_point_precise_t* linePoints = nullptr;

void Sparkline::build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, Scale scale) {
    if (!linePoints) linePoints = static_cast<lv_point_precise_t*>(lv_malloc(kLinePoints * sizeof *linePoints));
    colour_ = colour, scale_ = scale;
    obj_ = plain(parent);
    lv_obj_set_pos(obj_, x, y);
    lv_obj_set_size(obj_, w, h);
    lv_obj_add_event_cb(obj_, draw, LV_EVENT_DRAW_MAIN, this);
}

void Sparkline::touchable(lv_obj_t* area, graph::Shows shows, std::function<void(bool)> marked) {
    touch_.build(
        area,
        {obj_, colour_, [this](double across) { return plot() ? graph::pointAt(across, count_) : -1; },
         [this, shows](int i) {
             const auto p = plot();
             const int16_t v = points_[i];
             GraphTouch::Point at{
                 0, int(lv_obj_get_height(obj_)), {}, graph::reading(shows, v), graph::timeOf(i, count_, endsAt_)};
             if (p) at.x = p->x(i);
             if (p && v != kUnknown) at.dot = p->y(v);
             return at;
         },
         std::move(marked)});
}

void Sparkline::set(const Series& s) {
    const size_t n = std::min(s.points.size(), points_.size());
    const bool later = s.endsAt != endsAt_;
    endsAt_ = s.endsAt;
    if (n != count_ || !std::equal(s.points.begin(), s.points.begin() + n, points_.begin())) {
        std::copy(s.points.begin(), s.points.begin() + n, points_.begin());
        count_ = n;
        lv_obj_invalidate(obj_);
        touch_.refresh();
    } else if (later) {
        touch_.refresh();
    }
}

namespace {
/// The lowest and highest to draw: of the readings, and at least as far apart as the scale says. None without two points and a reading.
std::optional<std::pair<int, int>> rangeOf(const int16_t* points, size_t count, Sparkline::Scale scale) {
    int lo = INT32_MAX, hi = INT32_MIN;
    for (size_t i = 0; i < count; i++)
        if (points[i] != kUnknown) lo = std::min<int>(lo, points[i]), hi = std::max<int>(hi, points[i]);
    if (count < 2 || lo > hi) return std::nullopt;
    if (scale.fromZero) lo = std::min(lo, 0);
    if (hi - lo < scale.minSpan) {  // widen around the middle (from zero: upwards)
        const int extra = scale.minSpan - (hi - lo);
        if (!scale.fromZero) lo -= extra / 2;
        hi = lo + scale.minSpan;
    }
    return std::pair{lo, hi};
}
}  // namespace

std::optional<Sparkline::Plot> Sparkline::plot() const {
    const auto r = rangeOf(points_.data(), count_, scale_);
    if (!r) return std::nullopt;
    // The height leaves room for the line's width.
    return Plot{r->first, r->second, int(lv_obj_get_width(obj_)) - 1, int(lv_obj_get_height(obj_)) - 3,
                int(count_) - 1};
}

void Sparkline::draw(lv_event_t* e) {
    auto* self = static_cast<Sparkline*>(lv_event_get_user_data(e));
    const auto p = self->plot();
    if (!p) return;
    const size_t n = self->count_;
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    auto px = [&](size_t i) { return int32_t(a.x1 + p->x(i)); };
    auto py = [&](int v) { return int32_t(a.y1 + p->y(v)); };

    lv_layer_t* layer = lv_event_get_layer(e);
    const lv_opa_t opa =
        lv_obj_get_style_opa_recursive(lv_event_get_target_obj(e), LV_PART_MAIN);  // faded with its card
    lv_draw_triangle_dsc_t area;
    lv_draw_triangle_dsc_init(&area);
    area.color = self->colour_;
    area.opa = LV_OPA_20 * opa / 255;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = self->colour_;
    line.width = 2;
    line.opa = opa;
    line.round_start = line.round_end = 1;

    // Each run of known points: its area (two triangles a segment, down to the bottom) and its line.
    size_t used = 0;
    for (size_t i = 0; i < n;) {
        if (self->points_[i] == kUnknown) {
            i++;
            continue;
        }
        const size_t start = used;
        auto to = [&](lv_point_precise_t p) {
            linePoints[used++] = p;
            if (used - start < 2) return;
            const lv_point_precise_t p0 = linePoints[used - 2], p1 = linePoints[used - 1];
            if (p0.x == p1.x) return;  // a step straight up or down: no area
            area.p[0] = p0, area.p[1] = p1, area.p[2] = {p1.x, a.y2};
            lv_draw_triangle(layer, &area);
            area.p[0] = p0, area.p[1] = {p1.x, a.y2}, area.p[2] = {p0.x, a.y2};
            lv_draw_triangle(layer, &area);
        };
        for (; i < n && self->points_[i] != kUnknown; i++) {
            const int32_t y = py(self->points_[i]);
            if (self->scale_.steps && used > start && linePoints[used - 1].y != y) to({px(i), linePoints[used - 1].y});
            to({px(i), y});
        }
        if (used - start >= 2) {
            line.points = &linePoints[start];
            line.point_cnt = int32_t(used - start);
            lv_draw_line(layer, &line);
        }
    }
}

// ---- What's behind a card

void Skyline::build(lv_obj_t* parent, int x, int y, int w, int h, Paint paint, lv_color_t c, Band band, int radius) {
    if (!linePoints) linePoints = static_cast<lv_point_precise_t*>(lv_malloc(kLinePoints * sizeof *linePoints));
    paint_ = paint, colour_ = c, band_ = band, w_ = w, radius_ = radius;
    obj_ = plain(parent);
    lv_obj_set_pos(obj_, x, y);
    lv_obj_set_size(obj_, w, h);
    lv_obj_add_event_cb(obj_, draw, LV_EVENT_DRAW_MAIN, this);
}

void Skyline::faded(bool on) {
    if (on == faded_) return;
    faded_ = on;
    lv_obj_invalidate(obj_);
}

void Skyline::line(lv_color_t c, int width) { lineColour_ = c, lineWidth_ = width; }

void Skyline::set(const std::vector<int16_t>& points, Sparkline::Scale scale) {
    const auto r = rangeOf(points.data(), points.size(), scale);
    set(r ? points : std::vector<int16_t>{}, r ? r->first : 0, r ? r->second : 1);
}
void Skyline::set(const std::vector<int16_t>& points, int top) { set(points, 0, std::max(1, top)); }
void Skyline::set(const std::vector<int16_t>& points, int lo, int hi) {
    if (points == points_ && lo == lo_ && hi == hi_) return;
    points_ = points, lo_ = lo, hi_ = hi;
    lv_obj_invalidate(obj_);
}

lv_point_t Skyline::at(size_t i) const {
    const int v = std::clamp<int>(points_[i], lo_, hi_);
    return {int32_t(i) * (w_ - 1) / std::max<int32_t>(1, int32_t(points_.size()) - 1),
            band_.lowY - (v - lo_) * (band_.lowY - band_.highY) / (hi_ - lo_)};
}

std::optional<lv_point_t> Skyline::latest() const {
    for (size_t i = points_.size(); i-- > 0;)
        if (points_[i] != kUnknown) return at(i);
    return std::nullopt;
}

void Skyline::draw(lv_event_t* e) {
    const auto* self = static_cast<Skyline*>(lv_event_get_user_data(e));
    lv_obj_t* o = lv_event_get_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    lv_layer_t* layer = lv_event_get_layer(e);
    const bool fill = self->paint_ == Paint::fill;
    const lv_opa_t opa = self->faded_ ? LV_OPA_60 : LV_OPA_COVER;
    lv_draw_rect_dsc_t flat;
    lv_draw_rect_dsc_init(&flat);
    flat.bg_color = self->colour_, flat.bg_opa = fill ? opa : LV_OPA_COVER;
    lv_draw_triangle_dsc_t slope;
    lv_draw_triangle_dsc_init(&slope);
    slope.color = self->colour_, slope.opa = flat.bg_opa;
    const int32_t w = self->w_, h = lv_area_get_height(&a);
    auto paint = [&](int32_t x1, int32_t x2, int32_t y1, int32_t y2) {
        if (x1 > x2 || y1 > y2) return;
        const lv_area_t r{a.x1 + x1, a.y1 + y1, a.x1 + x2, a.y1 + y2};
        lv_draw_rect(layer, &flat, &r);
    };
    // Down to the foot, or to the card's round corner.
    const int32_t round = self->radius_;
    auto toFoot = [&](int32_t x1, int32_t x2, int32_t y1) {
        const int32_t l = std::max(x1, round), r = std::min(x2, w - 1 - round);
        paint(l, r, y1, h - 1);
        for (int32_t x = x1; x <= x2; x++) {
            if (x >= l && x <= r) {
                x = r;
                continue;
            }
            const double d = round - std::min(x, w - 1 - x) - 0.5;
            paint(x, x, y1, h - 1 - int32_t(std::ceil(round - std::sqrt(round * round - d * d))));
        }
    };
    const auto& p = self->points_;
    int32_t from = 0;  // covered up to here
    for (size_t i = 0; i + 1 < p.size(); i++) {
        if (p[i] == kUnknown || p[i + 1] == kUnknown) continue;
        const lv_point_t l = self->at(i), r = self->at(i + 1);
        const int32_t low = std::max(l.y, r.y), high = std::min(l.y, r.y);
        const int32_t end = i + 2 < p.size() ? r.x - 1 : r.x;  // the last step has its last column too
        if (fill) toFoot(l.x, end, low);
        else toFoot(from, l.x - 1, 0), paint(l.x, end, 0, high - 1);  // a gap, then over this step
        if (low != high) {
            // Its square corner is on the painted side.
            const int32_t side = fill ? low : high, x = (l.y > r.y) == fill ? r.x : l.x;
            slope.p[0] = {a.x1 + l.x, a.y1 + l.y}, slope.p[1] = {a.x1 + r.x, a.y1 + r.y};
            slope.p[2] = {a.x1 + x, a.y1 + side};
            lv_draw_triangle(layer, &slope);
        }
        from = end + 1;
    }
    if (!fill) toFoot(from, w - 1, 0);  // still to come
    if (!self->lineWidth_) return;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    // Mixed, not see-through: its steps overlap at their round ends.
    line.color = lv_color_mix(self->lineColour_, self->colour_, opa), line.width = self->lineWidth_;
    line.round_start = line.round_end = 1;
    for (size_t i = 0; i < p.size();) {
        size_t n = 0;
        for (; i < p.size() && p[i] != kUnknown && n < kLinePoints; i++) {
            const lv_point_t q = self->at(i);
            linePoints[n++] = {a.x1 + q.x, a.y1 + q.y};
        }
        line.points = linePoints, line.point_cnt = int32_t(n);
        if (n > 1) lv_draw_line(layer, &line);
        else if (!n) i++;
    }
}

void Backdrop::build(lv_obj_t* box, int w, int h, Kind kind, lv_color_t c, Sparkline::Scale scale) {
    kind_ = kind, scale_ = scale, w_ = w, h_ = h;
    constexpr int round = size::cardRadius - 1, sunH = 84, dayH = 52;
    switch (kind) {
        case Kind::none: return;
        case Kind::sun:  // it stands on the card's foot
            sky_.build(box, 0, h - sunH, w, sunH, Skyline::Paint::fill, c, {sunH, 13}, round);
            return shown(sky_.obj(), false);
        case Kind::day: {
            // It never touches the foot: that would say 0. Taller than what shows, to hide its own round top corners.
            sky_.build(box, 0, h - dayH - round, w, dayH + round, Skyline::Paint::cover, card(),
                       {round + 20, round + 5}, round);
            lv_obj_set_style_bg_color(sky_.obj(), c, 0);
            lv_obj_set_style_radius(sky_.obj(), round, 0);
            fillFaded(sky_.obj(), false);
            return shown(sky_.obj(), false);
        }
        case Kind::across:
        case Kind::up:
            window_ = plain(box);
            paper_ = rect(window_, 0, 0, w, h, c, round);
            shown(window_, false);
    }
}

void Backdrop::level(int percent, lv_color_t c) {
    shown(window_, percent > 0);
    if (percent <= 0) return;
    const int p = std::min(percent, 100), w = kind_ == Kind::across ? w_ * p / 100 : w_,
              h = kind_ == Kind::across ? h_ : h_ * p / 100;
    if (lv_obj_get_style_width(window_, LV_PART_MAIN) != w || lv_obj_get_style_height(window_, LV_PART_MAIN) != h) {
        lv_obj_set_pos(window_, 0, h_ - h);
        lv_obj_set_size(window_, w, h);
        lv_obj_set_pos(paper_, 0, h - h_);
    }
    bgColour(paper_, c);
}

void Backdrop::day(const std::vector<int16_t>& points) {
    sky_.set(points, scale_), shown(sky_.obj(), sky_.latest().has_value());
}
void Backdrop::solar(const SolarToday& today) {
    sky_.set(today.points, today.top), shown(sky_.obj(), sky_.latest().has_value());
}

void Backdrop::faded(bool on) {
    if (paper_) fillFaded(paper_, on);
    else if (kind_ == Kind::day) fillFaded(sky_.obj(), on);
    else if (kind_ == Kind::sun) sky_.faded(on);
}

void DayBars::build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, std::function<void(bool)> marked) {
    colour_ = colour;
    obj_ = plain(parent);
    lv_obj_set_pos(obj_, x, y);
    lv_obj_set_size(obj_, w, h);
    lv_obj_set_ext_click_area(obj_, 24);
    lv_obj_add_event_cb(obj_, draw, LV_EVENT_DRAW_MAIN, this);
    touch_.build(obj_,
                 {obj_, colour, [this](double across) { return graph::dayAt(across, length_, days_.size()); },
                  [this, h](int i) {
                      // Only the two bars that change: the rest fade when the finger comes down.
                      invalidate(lit_), invalidate(lit_ = i);
                      const Bar b = bar(i);
                      return GraphTouch::Point{
                          (b.x1 + b.x2 + 1) / 2, h - b.height, {}, graph::data(days_[i]), graph::dayOf(i, startsAt_)};
                  },
                  [this, marked = std::move(marked)](bool on) {
                      lv_obj_invalidate(obj_);
                      if (marked) marked(on);
                  }});
}

void DayBars::set(const std::vector<float>& days, int length, double high, int64_t startsAt) {
    if (days == days_ && length == length_ && startsAt == startsAt_) return;
    days_ = days, length_ = length, high_ = high, startsAt_ = startsAt;
    lv_obj_invalidate(obj_);
    if (touch_.at() >= int(days_.size())) GraphTouch::clear();  // a new month
    else touch_.refresh();
}

void DayBars::invalidate(int i) {
    if (i < 0 || i >= int(days_.size())) return;
    const Bar b = bar(i);
    lv_area_t a;
    lv_obj_get_coords(obj_, &a);
    a.x2 = a.x1 + b.x2, a.x1 += b.x1, a.y1 = a.y2 - b.height + 1;
    if (b.height) lv_obj_invalidate_area(obj_, &a);
}

DayBars::Bar DayBars::bar(size_t i) const {
    const int w = lv_obj_get_width(obj_), h = lv_obj_get_height(obj_);
    const int height = days_[i] <= 0 || high_ <= 0 ? 0 : std::max(2, int(days_[i] / high_ * h + 0.5));
    return {int(i) * w / length_ + 1, int(i + 1) * w / length_ - 3, height};
}

void DayBars::draw(lv_event_t* e) {
    auto* self = static_cast<DayBars*>(lv_event_get_user_data(e));
    lv_obj_t* o = lv_event_get_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = self->colour_;
    const lv_opa_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);  // faded with its card
    const int marked = self->touch_.at();
    for (int i = 0; i < int(self->days_.size()) && i < self->length_; i++) {
        const Bar b = self->bar(i);
        if (!b.height) continue;
        d.bg_opa = marked < 0 || marked == i ? opa : opa * LV_OPA_40 / 255;
        const lv_area_t r{a.x1 + b.x1, a.y2 - b.height + 1, a.x1 + b.x2, a.y2};
        lv_draw_rect(lv_event_get_layer(e), &d, &r);
    }
}

void CardGraph::build(lv_obj_t* box, const Frame& f, lv_color_t colour, Sparkline::Scale scale, graph::Shows shows) {
    cover_ = rect(box, 0, 0, f.w, f.h, f.ground, f.radius);
    const int w = f.w - f.left - f.right;
    spark_.build(cover_, f.left, f.top, w, f.height, colour, scale);
    constexpr int kTimeW = 60;
    for (int i = 0; i < f.times; i++) {
        lv_obj_t* t = label(cover_, font::detail(), muted());
        lv_obj_set_width(t, kTimeW);
        lv_obj_set_style_text_align(t,
                                    i == 0             ? LV_TEXT_ALIGN_LEFT
                                    : i == f.times - 1 ? LV_TEXT_ALIGN_RIGHT
                                                       : LV_TEXT_ALIGN_CENTER,
                                    0);
        // Under its own hour; the first and last keep inside the graph.
        onBaseline(t, f.left + std::clamp(w * i / (f.times - 1) - kTimeW / 2, 0, w - kTimeW), f.foot);
    }
    spark_.touchable(box, shows, [this](bool on) { shown(cover_, on); });
    shown(cover_, false);
}

void CardGraph::apply(const Series& s, bool stale) {
    const int n = int(lv_obj_get_child_count(cover_));  // the graph, then its times
    faded(lv_obj_get_child(cover_, 0), stale);
    for (int i = 1; i < n; i++) {
        lv_obj_t* t = lv_obj_get_child(cover_, i);
        text(t, graph::hourAgo(24 - 24 * (i - 1) / (n - 2), s.endsAt));
        faded(t, stale);
    }
    spark_.set(s);
}

// ---- The dot and age

void Freshness::build(lv_obj_t* parent, int right, int titleBaseline, lv_color_t colour, bool opens) {
    colour_ = colour;
    lv_obj_t* r = row(parent, 6);
    note_ = label(r, font::title(), muted());
    dot_ = rect(r, 0, 0, size::dot, size::dot, colour, LV_RADIUS_CIRCLE);
    age_ = label(r, font::age(), muted());
    if (opens) chevron_ = label(r, font::icon(), muted(), icon::forward);
    shown(note_, false), shown(age_, false);
    lv_obj_set_height(r, kDotRow);
    lv_obj_align(r, LV_ALIGN_TOP_RIGHT, -right, titleBaseline - 17);
}

void Freshness::apply(bool heard, bool stale, const std::string& age) {
    shown(dot_, heard);
    statusDot(dot_, colour_, !stale);
    text(age_, age);
    shown(age_, !age.empty());  // no gap beside the dot while live
}

void Freshness::tint(lv_color_t dot, lv_color_t text) {
    colour_ = dot;
    textColour(age_, text), textColour(note_, text);
    if (chevron_) textColour(chevron_, text);
}

void Freshness::note(const std::string& s) { text(note_, s), shown(note_, !s.empty()); }

// ---- Card

void Card::build(lv_obj_t* parent, int x, int y, int w, const Spec& spec) {
    spec_ = spec, w_ = w;
    constexpr int pad = size::cardPadding, titleBase = 27, valueBase = 81, footBase = 115;
    box_ = panel(parent, x, y, w, kH);
    back_.build(box_, w - 2, kH - 2, spec.backdrop, spec.fill, spec.scale);
    onBaseline(label(box_, font::icon(), spec.tint, spec.icon), pad - 1, titleBase + 3);
    onBaseline(label(box_, font::title(), spec.tint, spec.title), pad + 24, titleBase);
    fresh_.build(box_, pad, titleBase, spec.tint);

    body_ = plain(box_);
    lv_obj_set_size(body_, w - 2, kH - 2);
    value_ = label(body_, font::value(), ink(), "–");
    onBaseline(value_, pad - 1, valueBase);
    unit_ = label(body_, font::body(), muted());
    left_ = label(body_, font::detail(), muted());
    onBaseline(left_, pad, footBase);
    right_ = label(body_, font::detail(), muted());
    endsAt(right_, w - 2 - pad, footBase);
    warnIcon_ = label(body_, font::icon(), rust(), icon::warning);
    onBaseline(warnIcon_, pad - 1, footBase + 3);
    shown(warnIcon_, false);
    lv_label_set_long_mode(left_, LV_LABEL_LONG_DOT);  // a long warning ends in "…"

    if (spec.backdrop == Backdrop::Kind::day || spec.backdrop == Backdrop::Kind::sun)
        graph_.build(box_, {w - 2, kH - 2, pad, pad, 42, 52, 117, 3, card(), size::cardRadius - 1}, spec.tint,
                     spec.scale, spec.shows);
}

void Card::apply(const Cell& c, const Series* day, const SolarToday* sun) {
    const bool warned = !c.warning.empty();
    borderColour(box_, warned && !c.stale ? rust() : cardEdge());
    fresh_.apply(c.heard, c.stale, c.age);
    faded(body_, c.stale), back_.faded(c.stale);

    textColour(value_, !c.heard ? muted() : toneColour(c.tone));
    const bool moved = strcmp(lv_label_get_text(value_), c.value.c_str()) != 0;
    text(value_, c.value);
    text(unit_, c.unit);
    if (moved || lv_obj_get_x(unit_) == 0) {  // beside the value, on its baseline
        lv_obj_update_layout(value_);
        onBaseline(unit_, lv_obj_get_x(value_) + lv_obj_get_width(value_) + 5, 81);
    }
    const int indent = warned ? 24 : 0, leftX = size::cardPadding + indent;
    if (lv_obj_get_x(left_) != leftX || lv_obj_get_width(left_) == 0) {
        lv_obj_set_x(left_, leftX);
        lv_obj_set_width(left_, warned ? w_ - 2 - 2 * size::cardPadding - indent : LV_SIZE_CONTENT);
    }
    text(left_, warned ? c.warning : c.left);
    textColour(left_, warned ? rust() : muted());
    text(right_, c.right);
    shown(right_, !warned);
    shown(warnIcon_, warned);

    const Series& s = c.heard && day ? *day : Series{};
    switch (spec_.backdrop) {
        case Backdrop::Kind::across:
        case Backdrop::Kind::up: back_.level(c.meter, toneFill(c.tone, spec_.fill)); break;
        case Backdrop::Kind::sun: back_.solar(c.heard && sun ? *sun : SolarToday{}), graph_.apply(s, c.stale); break;
        case Backdrop::Kind::day: back_.day(s.points), graph_.apply(s, c.stale); break;
        case Backdrop::Kind::none: break;
    }
}

// ---- The heater's, the fan's and Space Beam's state

void StateBox::build(lv_obj_t* parent, int x, int y, int w, const Spec& spec) {
    spec_ = spec, w_ = w;
    const int e = size::stateEdge, h = spec.page ? kPageH : Card::kH, pad = spec.page ? 18 : 15,
              base = spec.page ? 29 : 26;
    box_ = rect(parent, x, y, w, h, card(), size::cardRadius);
    lv_obj_set_style_border_width(box_, e, 0);
    lv_obj_set_style_border_color(box_, cardEdge(), 0);
    lv_obj_set_style_bg_color(box_, pressed_ = cardEdge(), LV_STATE_PRESSED);
    icon_ = label(box_, font::icon(), muted(), spec.icon);
    onBaseline(icon_, pad - 1, base + 3);
    title_ = label(box_, font::title(), muted(), spec.title);
    onBaseline(title_, pad + 24, base);
    fresh_.build(box_, pad, base, spec.tint, !spec.page);

    body_ = plain(box_);
    lv_obj_set_size(body_, w - 2 * e, h - 2 * e);
    word_ = label(body_, spec.page ? font::value() : font::word(), muted(), "–");
    onBaseline(word_, pad - 1, spec.page ? 80 : 78);
    line_ = label(body_, font::heading(), ink());
    onBaseline(line_, pad, spec.page ? 114 : 112);
    note_ = label(body_, spec.page ? font::body() : font::detail(), muted());
    if (spec.figures) {
        const int right = w - 2 * e - pad;
        endsAt(used_ = label(body_, font::title(), muted()), right, 61);
        endsAt(limit_ = label(body_, font::detail(), muted()), right, 79);
        onBaseline(left_ = label(body_, font::detail(), muted()), pad, 112);
        endsAt(right_ = label(body_, font::detail(), muted()), right, 112);
    } else if (!spec.page) {
        constexpr int barTop = 38, barH = Card::kH - 4 - 12 - barTop;
        bar_ =
            rect(body_, w - 2 * e - 13 - size::barWidth, barTop, size::barWidth, barH, spec.track, size::barWidth / 2);
        fill_ = rect(bar_, 0, 0, size::barWidth, 0, background(), size::barWidth / 2);
        shown(bar_, false);
    }
}

void StateBox::apply(const StateCard& c, const std::string& note) {
    using Look = DeviceState::Look;
    const DeviceState& s = c.state;
    const bool solid = s.look == Look::running && !c.stale, waiting = s.look == Look::waiting && !c.stale;
    const bool bad = s.fault && !c.stale, grey = s.look == Look::off || s.look == Look::unknown;
    const lv_color_t dark = background(), small = solid ? dark : bad ? rust() : muted();
    bgColour(box_, solid ? spec_.tint : card());
    borderColour(box_, bad ? rust() : solid || waiting ? spec_.tint : cardEdge());
    // Under the finger: a solid card darkens but stays its colour, or it would look switched off.
    const lv_color_t pressed = solid ? spec_.pressed : cardEdge();
    if (!lv_color_eq(pressed_, pressed)) lv_obj_set_style_bg_color(box_, pressed_ = pressed, LV_STATE_PRESSED);
    const lv_color_t head = solid ? dark : bad ? rust() : waiting ? spec_.tint : muted();
    textColour(icon_, head), textColour(title_, head);
    fresh_.tint(solid ? dark : spec_.tint, small);
    fresh_.note(note);
    fresh_.apply(c.heard, c.stale, c.age);

    faded(body_, c.stale);
    const lv_font_t* f = s.word.size() > 12 ? font::heading()
                         : spec_.page       ? font::value()
                                            : font::word();  // "Clean complete"
    if (lv_obj_get_style_text_font(word_, LV_PART_MAIN) != f) {
        lv_obj_set_style_text_font(word_, f, 0);
        onBaseline(word_, (spec_.page ? 18 : 15) - 1, spec_.page ? 80 : 78);
    }
    text(word_, s.word);
    textColour(word_, solid ? dark : grey && !bad ? muted() : ink());
    text(line_, s.line);
    textColour(line_, solid ? dark : ink());
    const bool barred = bar_ && s.bar > 0;
    const int pad = spec_.page ? 18 : 15, right = w_ - 2 * size::stateEdge - pad - (barred ? 24 : 0);
    // The small line: at the right of the larger one, or in its place. A page has room for one of them.
    text(note_, spec_.page && !s.line.empty() ? "" : s.note);
    textColour(note_, small);
    const int base = spec_.page ? 110 : 112;
    const bool alone = s.line.empty();
    if (const int want = alone ? pad : right; want != noteAt_) {
        noteAt_ = want;
        if (alone) {
            lv_label_set_long_mode(note_, LV_LABEL_LONG_DOT);
            lv_obj_set_width(note_, right - pad);
            lv_obj_set_style_text_align(note_, LV_TEXT_ALIGN_LEFT, 0);
            onBaseline(note_, pad, base);
        } else {
            endsAt(note_, right, base);
        }
    }
    if (!bar_) return;
    shown(bar_, barred);
    if (!barred) return;
    bgColour(bar_, solid ? spec_.track : cardEdge());
    bgColour(fill_, solid ? dark : ink());
    const int full = lv_obj_get_style_height(bar_, LV_PART_MAIN), fh = full * std::min(s.bar, s.barOf) / s.barOf;
    if (lv_obj_get_style_height(fill_, LV_PART_MAIN) != fh)
        lv_obj_set_height(fill_, fh), lv_obj_set_y(fill_, full - fh);
}

void StateBox::apply(const SpaceBeamCard& c) {
    apply(static_cast<const StateCard&>(c));
    const lv_color_t colour = c.state.look == DeviceState::Look::running && !c.stale ? background() : muted();
    for (auto [l, s] : {std::pair{used_, &c.used}, {limit_, &c.limit}, {left_, &c.left}, {right_, &c.right}})
        text(l, *s), textColour(l, colour);
}

// ---- Inside, on a page

void InsideBlock::build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t chart, Sparkline::Scale scale,
                        graph::Shows shows) {
    lv_obj_t* box = plain(parent);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    constexpr int l = 8, r = 14;
    onBaseline(label(box, font::body(), muted(), "Inside"), l, 33);
    fresh_.build(box, r, 33, muted());
    value_ = label(box, font::hero(), ink(), "–");
    onBaseline(value_, l - 3, 131);
    day_ = plain(box);
    lv_obj_set_pos(day_, 0, 160);
    lv_obj_set_size(day_, w, h - 160);
    spark_.build(day_, l, 6, w - l - r, 60, chart, scale);
    spark_.touchable(day_, shows);
    under_ = label(day_, font::detail(), muted());
    onBaseline(under_, l, h - 160 - 11);
    span_ = label(day_, font::detail(), muted());
    endsAt(span_, w - r, h - 160 - 11);
}

void InsideBlock::apply(const Cell& c, const Series& day, const std::string& under, const std::string& span,
                        bool dayOld) {
    fresh_.apply(c.heard, c.stale, c.age);
    text(value_, c.value);
    textColour(value_, c.heard ? toneColour(c.tone) : muted());
    faded(value_, c.stale);
    shown(day_, !under.empty() || day.drawn());
    faded(day_, dayOld);
    text(under_, under);
    text(span_, span);
    spark_.set(day);
}

// ---- Status bar

void vial(lv_obj_t* parent, int w) {
    const int h = w > 21 ? 11 : 9;
    lv_obj_t* tube = plain(parent);
    lv_obj_set_size(tube, w, h);
    lv_obj_center(tube);
    lv_obj_set_style_radius(tube, 2, 0);
    lv_obj_set_style_border_color(tube, muted(), 0);
    lv_obj_set_style_border_width(tube, 2, 0);
    lv_obj_center(rect(parent, 0, 0, 4, 4, muted(), LV_RADIUS_CIRCLE));
    for (int dx : {-4, 4}) lv_obj_align(rect(parent, 0, 0, 2, h, muted(), 0), LV_ALIGN_CENTER, dx, 0);
}

void StatusBar::build(lv_obj_t* parent, const char* back, lv_color_t tint, lv_event_cb_t onBack,
                      lv_event_cb_t onSettings, lv_event_cb_t onLevel) {
    const int base = 32;
    if (back) {
        // A back button the height of a touch target: the chevron and the page's name.
        lv_obj_t* b = plain(parent);
        lv_obj_set_pos(b, 4, 0);
        lv_obj_set_size(b, 200, kTop);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_opa(b, LV_OPA_60, LV_STATE_PRESSED);  // cheap: the text dims (children inherit it)
        lv_obj_add_event_cb(b, onBack, LV_EVENT_CLICKED, nullptr);
        onBaseline(label(b, font::icon(), tint, icon::back), 8, base - 1);
        onBaseline(label(b, font::heading(), tint, back), 30, base);
    } else {
        clock_ = label(parent, font::heading(), ink(), "");
        onBaseline(clock_, 18, base);
        date_ = label(parent, font::detail(), muted(), "");
    }
    lv_obj_t* right = row(parent, 8);
    if (back) clock_ = label(right, font::heading(), ink(), "");
    icon_ = label(right, font::icon(), muted(), icon::offline);
    if (!back) link_ = label(right, font::detail(), muted(), "");
    if (onLevel) {
        // In a 44 px touch target; the gear's sits close after it, as in the mockup.
        lv_obj_t* b = plain(right);
        lv_obj_set_size(b, 44, 44);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, onLevel, LV_EVENT_CLICKED, nullptr);
        vial(b, 21);
    }
    if (onSettings) {
        // A touch target around the gear (44 px), muted like the status around it.
        lv_obj_t* b = plain(right);
        lv_obj_set_size(b, 44, 44);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, onSettings, LV_EVENT_CLICKED, nullptr);
        lv_obj_center(label(b, font::icon(), muted(), icon::settings));
    }
    // Centred where the row sat before the gear: its 44 px touch target makes the row taller, and the row
    // centres its items, so the top moves up by the extra height's half to keep them level with the clock.
    const int textH = std::max(font::icon()->line_height, (back ? font::heading() : font::detail())->line_height);
    const int rowH = onSettings || onLevel ? std::max(textH, 44) : textH;
    lv_obj_align(right, LV_ALIGN_TOP_RIGHT, -18, (back ? 7 : 13) + textH / 2 - rowH / 2);
}

void StatusBar::apply(const Status& s) {
    text(clock_, s.clock);
    if (date_) {
        const bool moved = strcmp(lv_label_get_text(date_), s.date.c_str()) != 0 || lv_obj_get_x(date_) == 0;
        text(date_, s.date);
        if (moved) {
            lv_obj_update_layout(clock_);
            onBaseline(date_, lv_obj_get_x(clock_) + lv_obj_get_width(clock_) + 12, 32);
        }
    }
    using L = Status::Link;
    text(icon_, s.link == L::online ? icon::online : icon::offline);
    textColour(icon_, s.link == L::online       ? forest()
                      : s.link == L::connecting ? mustard()
                      : s.link == L::offline    ? rust()
                                                : muted());
    if (link_)
        text(link_, s.link == L::online       ? "Online"
                    : s.link == L::connecting ? "Connecting"
                    : s.link == L::offline    ? "Offline"
                                              : "Bench · mock data");
}

}  // namespace hub::ui
