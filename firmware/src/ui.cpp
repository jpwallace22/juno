#include "ui.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "theme.h"
#include "uptime.h"

namespace hub::ui {

using namespace theme;

// ---- Helpers

namespace {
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

// The height of a font's digits and capitals (Nunito: 0.705 em), for centring type by what you see.
int capHeight(const lv_font_t* f) { return (f->line_height - f->base_line) * 705 / 1011; }
}  // namespace

lv_obj_t* panel(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = rect(parent, x, y, w, h, card(), size::cardRadius);
    lv_obj_set_style_border_color(o, cardEdge(), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    return o;
}

namespace {
// The edge: the card's own rounded shape (inside its border) in the edge's colour, cut to the left
// accentEdge pixels, so it follows the corners exactly. Drawn after the card's background and border.
// The colour lives in the object's user data.
void drawEdge(lv_event_t* e) {
    lv_obj_t* o = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    // Where the card is drawn: its coordinates, shrunk while it's pressed in (pressable).
    const int32_t tw = lv_obj_get_style_transform_width(o, LV_PART_MAIN), th = lv_obj_get_style_transform_height(o, LV_PART_MAIN);
    a.x1 -= tw, a.x2 += tw, a.y1 -= th, a.y2 += th;
    lv_area_t inner = {a.x1 + 1, a.y1 + 1, a.x2 - 1, a.y2 - 1};  // inside the 1 px border
    lv_area_t strip = {inner.x1, inner.y1, inner.x1 + size::accentEdge - 1, inner.y2};
    const lv_area_t old = layer->_clip_area;
    const lv_area_t clip = {std::max(old.x1, strip.x1), std::max(old.y1, strip.y1), std::min(old.x2, strip.x2),
                            std::min(old.y2, strip.y2)};
    if (clip.x1 > clip.x2 || clip.y1 > clip.y2) return;  // this redraw doesn't touch the edge
    layer->_clip_area = clip;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(uint32_t(uintptr_t(lv_obj_get_user_data(o))) & 0xFFFFFF);
    d.bg_opa = LV_OPA_COVER;
    d.radius = size::cardRadius - 1;
    lv_draw_rect(layer, &d, &inner);
    layer->_clip_area = old;
}
}  // namespace

lv_obj_t* edgedPanel(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t tint) {
    lv_obj_t* box = panel(parent, x, y, w, h);
    lv_obj_set_user_data(box, (void*)uintptr_t(lv_color_to_u32(tint) & 0xFFFFFF));
    lv_obj_add_event_cb(box, drawEdge, LV_EVENT_DRAW_MAIN_END, nullptr);
    return box;
}

void edgeColour(lv_obj_t* box, lv_color_t c) {
    void* v = (void*)uintptr_t(lv_color_to_u32(c) & 0xFFFFFF);
    if (lv_obj_get_user_data(box) == v) return;
    lv_obj_set_user_data(box, v);
    lv_obj_invalidate(box);
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t colour, const char* s) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, colour, 0);
    lv_label_set_text(l, s);
    return l;
}

void onBaseline(lv_obj_t* l, int x, int baseline) {
    const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
    lv_obj_set_pos(l, x, baseline - (f->line_height - f->base_line));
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
    lv_obj_add_event_cb(b, [](lv_event_t* e) {
        const int tag = int(intptr_t(lv_event_get_user_data(e)));  // the kind, signed by the direction
        stepping.onStep = OnStep(lv_obj_get_user_data(lv_event_get_target_obj(e))), stepping.by = tag > 0 ? 1 : -1;
        stepping.hold.press(Hold::Kind(std::abs(tag) - 1), nowMs());
    }, LV_EVENT_PRESSED, (void*)intptr_t(by * (int(kind) + 1)));
    lv_obj_add_event_cb(b, [](lv_event_t*) {
        if (const auto s = stepping.hold.held(nowMs()); s.now) stepping.onStep(stepping.by, s.big, true);
    }, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(b, [](lv_event_t*) {
        if (stepping.hold.release()) stepping.onStep(stepping.by, false, false);
    }, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(b, [](lv_event_t*) { letGo(); }, LV_EVENT_PRESS_LOST, nullptr);
}

bool holding() { return stepping.hold.down(); }
void letGo() { stepping.hold.release(); }

void statusDot(lv_obj_t* dot, lv_color_t colour, bool live) {
    bgColour(dot, colour);
    if (!lv_color_eq(lv_obj_get_style_border_color(dot, LV_PART_MAIN), colour)) lv_obj_set_style_border_color(dot, colour, 0);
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

lv_color_t toneColour(Tone t) { return t == Tone::warn ? mustard() : t == Tone::bad ? rust() : ink(); }

// ---- Sparkline

void Sparkline::build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, Scale scale) {
    colour_ = colour, scale_ = scale;
    obj_ = plain(parent);
    lv_obj_set_pos(obj_, x, y);
    lv_obj_set_size(obj_, w, h);
    lv_obj_add_event_cb(obj_, draw, LV_EVENT_DRAW_MAIN, this);
}

void Sparkline::set(const Series& s) {
    const size_t n = std::min(s.points.size(), points_.size());
    if (n == count_ && std::equal(s.points.begin(), s.points.begin() + n, points_.begin())) return;
    std::copy(s.points.begin(), s.points.begin() + n, points_.begin());
    count_ = n;
    lv_obj_invalidate(obj_);
}

void Sparkline::draw(lv_event_t* e) {
    auto* self = static_cast<Sparkline*>(lv_event_get_user_data(e));
    const size_t n = self->count_;
    int lo = INT32_MAX, hi = INT32_MIN;
    for (size_t i = 0; i < n; i++)
        if (self->points_[i] != kUnknown) lo = std::min<int>(lo, self->points_[i]), hi = std::max<int>(hi, self->points_[i]);
    if (n < 2 || lo > hi) return;
    if (self->scale_.fromZero) lo = std::min(lo, 0);
    if (hi - lo < self->scale_.minSpan) {  // widen around the middle (from zero: upwards)
        const int extra = self->scale_.minSpan - (hi - lo);
        if (!self->scale_.fromZero) lo -= extra / 2;
        hi = lo + self->scale_.minSpan;
    }
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int w = lv_area_get_width(&a) - 1, h = lv_area_get_height(&a) - 3;  // room for the line's width
    auto px = [&](size_t i) { return int32_t(a.x1 + int(i) * w / int(n - 1)); };
    auto py = [&](int v) { return int32_t(a.y2 - 1 - (v - lo) * h / (hi - lo)); };

    lv_layer_t* layer = lv_event_get_layer(e);
    lv_draw_triangle_dsc_t area;
    lv_draw_triangle_dsc_init(&area);
    area.color = self->colour_;
    area.opa = LV_OPA_20;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = self->colour_;
    line.width = 2;
    line.round_start = line.round_end = 1;

    // Each run of known points: its area (two triangles a segment, down to the bottom) and its line.
    size_t used = 0;
    for (size_t i = 0; i < n;) {
        if (self->points_[i] == kUnknown) { i++; continue; }
        const size_t start = used;
        auto to = [&](lv_point_precise_t p) {
            self->line_[used++] = p;
            if (used - start < 2) return;
            const lv_point_precise_t p0 = self->line_[used - 2], p1 = self->line_[used - 1];
            if (p0.x == p1.x) return;  // a step straight up or down: no area
            area.p[0] = p0, area.p[1] = p1, area.p[2] = {p1.x, a.y2};
            lv_draw_triangle(layer, &area);
            area.p[0] = p0, area.p[1] = {p1.x, a.y2}, area.p[2] = {p0.x, a.y2};
            lv_draw_triangle(layer, &area);
        };
        for (; i < n && self->points_[i] != kUnknown; i++) {
            const int32_t y = py(self->points_[i]);
            if (self->scale_.steps && used > start && self->line_[used - 1].y != y) to({px(i), self->line_[used - 1].y});
            to({px(i), y});
        }
        if (used - start >= 2) {
            line.points = &self->line_[start];
            line.point_cnt = int32_t(used - start);
            lv_draw_line(layer, &line);
        }
    }
}

// ---- A page's dot and age

void Freshness::build(lv_obj_t* parent, int right, int titleBaseline, lv_color_t colour) {
    colour_ = colour;
    lv_obj_t* r = row(parent, 6);
    dot_ = rect(r, 0, 0, 7, 7, colour, LV_RADIUS_CIRCLE);
    age_ = label(r, font::title(), muted());
    lv_label_set_text(age_, "");
    lv_obj_set_height(r, kDotRow);
    lv_obj_align(r, LV_ALIGN_TOP_RIGHT, -right, titleBaseline - 17);
}

void Freshness::apply(bool heard, bool stale, const std::string& age) {
    shown(dot_, heard);
    statusDot(dot_, colour_, !stale);
    text(age_, age);
    shown(age_, !age.empty());
}

// ---- Card

void Card::build(lv_obj_t* parent, int x, int y, int w, int h, const Spec& spec) {
    spec_ = spec, w_ = w;
    const bool hero = spec.size == Size::hero;
    const int padL = size::accentEdge + (hero ? 18 : 16), padR = hero ? 18 : 16;
    const int subH = spec.subLine ? 26 : 0;  // room for the second detail line, taken from above

    // The accent edge: the card is filled with the device's colour and covered by the card's own
    // colour except for the edge's width, so the edge follows the rounded corners.
    box_ = edgedPanel(parent, x, y, w, h, spec.tint);

    // Header: icon and title; the dot and age (and a chevron) on the right.
    const int titleBase = hero ? 29 : 27;
    lv_obj_t* icon = label(box_, font::icon(), spec.tint, spec.icon);
    onBaseline(icon, padL - 1, titleBase + 3);
    onBaseline(label(box_, font::title(), spec.tint, spec.title), padL + 23, titleBase);
    lv_obj_t* right = row(box_, 6);
    dot_ = rect(right, 0, 0, 7, 7, spec.tint, LV_RADIUS_CIRCLE);
    age_ = label(right, font::title(), muted());
    lv_label_set_text(age_, "");
    if (spec.opens) label(right, font::icon(), muted(), icon::forward);
    lv_obj_set_height(right, kDotRow);
    lv_obj_align(right, LV_ALIGN_TOP_RIGHT, -padR + 1, titleBase - 17);

    // The value, vertically centred between the header and the detail line (hero), or on a fixed line.
    // Inside with the air under it has less room: a smaller number, clear of the title.
    const lv_font_t* valueFont = !hero ? font::value() : spec.subLine && !spec.meter ? font::heroSmall() : font::hero();
    valueFont_ = valueFont;
    const int cap = capHeight(valueFont);
    if (hero) {
        const int top = 34, bottom = h - 34 - subH, content = cap + (spec.meter ? 30 : 0);
        valueBase_ = top + (bottom - top - content) / 2 + cap;
    } else {
        valueBase_ = 80;
    }
    valueX_ = padL - 2;
    value_ = label(box_, valueFont, ink(), "–");
    onBaseline(value_, valueX_, valueBase_);
    unit_ = label(box_, hero ? font::word() : font::body(), muted());

    const lv_font_t* detailFont = hero && spec.meter ? font::body() : font::detail();
    const int detailBase = h - (hero ? 16 : 14) - subH;
    left_ = label(box_, detailFont, muted());
    onBaseline(left_, padL, detailBase);
    right_ = label(box_, detailFont, muted());
    lv_obj_set_width(right_, w - padL - padR);
    lv_obj_set_style_text_align(right_, LV_TEXT_ALIGN_RIGHT, 0);
    // A tile with a meter has the meter at the bottom and its one detail (right) on the value's line.
    rightOnValueLine_ = spec.meter && !hero;
    onBaseline(right_, padL, rightOnValueLine_ ? valueBase_ : detailBase);

    // A warning (a fault the device reports) takes the detail line's place: the triangle and the hub's
    // words, in the warning colour; cut short with "…" if it doesn't fit (docs/DESIGN.md).
    warnIcon_ = label(box_, font::icon(), rust(), icon::warning);
    onBaseline(warnIcon_, padL - 1, detailBase + 3);
    warnText_ = label(box_, detailFont, rust());
    lv_label_set_long_mode(warnText_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(warnText_, w - padL - padR - 24);
    onBaseline(warnText_, padL + 23, detailBase);
    shown(warnIcon_, false);
    shown(warnText_, false);

    // The second detail line: muted, in the detail size, at the card's foot (it stays under a warning).
    if (spec.subLine) {
        subWord_ = label(box_, font::detail(), ink());
        lv_label_set_text(subWord_, "");
        onBaseline(subWord_, padL, h - 14);
        subLeft_ = label(box_, font::detail(), muted());
        onBaseline(subLeft_, padL, h - 14);
        subRight_ = label(box_, font::detail(), muted());
        lv_obj_set_width(subRight_, w - padL - padR);
        lv_obj_set_style_text_align(subRight_, LV_TEXT_ALIGN_RIGHT, 0);
        onBaseline(subRight_, padL, h - 14);
    }

    if (spec.meter) {
        meterW_ = w - padL - padR;
        const int my = hero ? valueBase_ + 22 : h - 14 - size::meterHeight;
        rect(box_, padL, my, meterW_, size::meterHeight, track(), size::meterHeight / 2);
        meterFill_ = rect(box_, padL, my, 0, size::meterHeight, spec.tint, size::meterHeight / 2);
    }
    if (spec.sparkline) {
        const int sw = hero ? (w - padL - padR) * 2 / 5 : 70, sh = hero ? 46 : 28;
        spark_.build(box_, w - padR - sw, valueBase_ + 2 - sh, sw, sh, spec.tint, spec.scale);
    }
}

void Card::apply(const Cell& c, const Series* day) {
    // Colours: the edge in the device's colour (red while a warning is live, else the level's colour
    // while it's low or bad; plain if never heard); the dot in the device's colour, filled while live and
    // outlined once stale (with the age); the value in its tone, faded once stale.
    const bool live = c.heard && !c.stale;
    const bool alarm = live && (c.tone == Tone::warn || c.tone == Tone::bad);
    edgeColour(box_, !c.heard                       ? cardEdge()
                     : live && !c.warning.empty() ? rust()
                     : alarm                      ? toneColour(c.tone)
                                                  : spec_.tint);
    shown(dot_, c.heard);
    statusDot(dot_, spec_.tint, !c.stale);
    text(age_, c.age);
    shown(age_, !c.age.empty());  // no gap beside the dot while live

    const lv_font_t* f = c.word ? font::word() : valueFont_;
    if (lv_obj_get_style_text_font(value_, LV_PART_MAIN) != f) {
        lv_obj_set_style_text_font(value_, f, 0);
        onBaseline(value_, valueX_, valueBase_);
    }
    const lv_color_t vc = !c.heard ? muted() : toneColour(c.tone);
    textColour(value_, vc);
    const lv_opa_t opa = c.stale ? LV_OPA_50 : LV_OPA_COVER;
    if (lv_obj_get_style_text_opa(value_, LV_PART_MAIN) != opa) lv_obj_set_style_text_opa(value_, opa, 0);
    const bool moved = strcmp(lv_label_get_text(value_), c.value.c_str()) != 0;
    text(value_, c.value);
    text(unit_, c.unit);
    if (moved || lv_obj_get_x(unit_) == 0) {
        // Beside the value, on the same baseline.
        lv_obj_update_layout(value_);
        const lv_font_t* uf = lv_obj_get_style_text_font(unit_, LV_PART_MAIN);
        lv_obj_set_pos(unit_, lv_obj_get_x(value_) + lv_obj_get_width(value_) + 3,
                       valueBase_ - (uf->line_height - uf->base_line));
    }
    text(left_, c.left);
    text(right_, c.right);
    const bool warned = !c.warning.empty();
    text(warnText_, c.warning);
    shown(warnIcon_, warned);
    shown(warnText_, warned);
    shown(left_, !warned);
    shown(right_, !warned || rightOnValueLine_);
    if (subLeft_) {
        if (strcmp(lv_label_get_text(subWord_), c.subWord.c_str())) {  // subLeft follows it
            text(subWord_, c.subWord);
            lv_obj_update_layout(subWord_);
            lv_obj_set_x(subLeft_, lv_obj_get_x(subWord_) + (c.subWord.empty() ? 0 : lv_obj_get_width(subWord_) + 14));
        }
        textColour(subWord_, toneColour(c.subTone));
        text(subLeft_, c.subLeft);
        text(subRight_, c.subRight);
    }

    if (meterFill_) {
        const int fw = c.meter < 0 ? 0 : meterW_ * std::min(c.meter, 100) / 100;
        if (lv_obj_get_width(meterFill_) != fw) lv_obj_set_width(meterFill_, fw);
        bgColour(meterFill_, c.tone == Tone::warn || c.tone == Tone::bad ? toneColour(c.tone) : spec_.tint);
    }
    if (spec_.sparkline && day) spark_.set(*day);
}

// ---- Status bar

void StatusBar::build(lv_obj_t* parent, const char* back, lv_color_t tint, lv_event_cb_t onBack, lv_event_cb_t onBell,
                      lv_event_cb_t onLevel) {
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
        // A spirit level (no such icon in the icon font): a 20 × 8 vial, its bubble and two marks,
        // muted, in a 44 px touch target. The bell's target sits close after it, as in the mockup.
        lv_obj_t* b = plain(right);
        lv_obj_set_size(b, 44, 44);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_set_style_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, onLevel, LV_EVENT_CLICKED, nullptr);
        lv_obj_t* vial = plain(b);
        lv_obj_set_size(vial, 21, 9);
        lv_obj_center(vial);
        lv_obj_set_style_radius(vial, 2, 0);
        lv_obj_set_style_border_color(vial, muted(), 0);
        lv_obj_set_style_border_width(vial, 2, 0);
        lv_obj_t* dot = rect(b, 0, 0, 4, 4, muted(), LV_RADIUS_CIRCLE);
        lv_obj_center(dot);
        for (int dx : {-4, 4}) {
            lv_obj_t* mark = rect(b, 0, 0, 2, 9, muted(), 0);
            lv_obj_align(mark, LV_ALIGN_CENTER, dx, 0);
        }
    }
    if (onBell) {
        // A touch target around the bell (44 px), muted like the status around it.
        lv_obj_t* b = plain(right);
        lv_obj_set_size(b, 44, 44);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_opa(b, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, onBell, LV_EVENT_CLICKED, nullptr);
        lv_obj_center(label(b, font::icon(), muted(), icon::notifications));
    }
    // Centred where the row sat before the bell: its 44 px touch target makes the row taller, and the row
    // centres its items, so the top moves up by the extra height's half to keep them level with the clock.
    const int textH = std::max(font::icon()->line_height, (back ? font::heading() : font::detail())->line_height);
    const int rowH = onBell || onLevel ? std::max(textH, 44) : textH;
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
    textColour(icon_, s.link == L::online ? forest() : s.link == L::connecting ? mustard() : s.link == L::offline ? rust() : muted());
    if (link_)
        text(link_, s.link == L::online ? "Online" : s.link == L::connecting ? "Connecting" : s.link == L::offline ? "Offline" : "Bench · mock data");
}

}  // namespace hub::ui
