#include "level_page.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "theme.h"

namespace hub::levelpage {

namespace {
using namespace theme;
using ui::label;
using ui::onBaseline;
using ui::text;
using ui::textColour;

std::function<void()> back;
ui::StatusBar bar;

// The dashboard's frame: the numbers where its left column is, the van in the right one.
constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kBottom = 480 - kG;
constexpr int kLeftW = 300, kRightX = kM + kLeftW + kG, kRightW = 800 - kM - kRightX, kH = kBottom - kTop;

// The left card: three sections (head to foot, front to back, blocks), each a title over its line.
lv_obj_t *headWord, *headValue, *endsWord, *endsValue, *blocks;

// The right card, in the mockup's coordinates (466 × 424): the van with the cab at the bottom and the
// driver side on the right, as you stand at the screen.
constexpr int kCx = 233, kCy = 196, kRing = 92, kBubble = 14;
constexpr double kRingDeg = 2;  // the outer ring is 2° off level (the inner one 1°)
lv_obj_t* bubble;
struct Badge {
    lv_obj_t *box, *num;
    int shown = -1;  // the stack it shows (restyled only when that changes)
};
Badge badges[kTires];

lv_obj_t* shape(lv_obj_t* parent, int x, int y, int w, int h, int radius) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, lv_obj_flag_t(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}
lv_obj_t* filled(lv_obj_t* parent, int x, int y, int w, int h, int radius, lv_color_t c) {
    lv_obj_t* o = shape(parent, x, y, w, h, radius);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}
lv_obj_t* outlined(lv_obj_t* parent, int x, int y, int w, int h, int radius, lv_color_t c, int width) {
    lv_obj_t* o = shape(parent, x, y, w, h, radius);
    lv_obj_set_style_border_color(o, c, 0);
    lv_obj_set_style_border_width(o, width, 0);
    return o;
}
lv_obj_t* circle(lv_obj_t* parent, int cx, int cy, int r) { return shape(parent, cx - r, cy - r, 2 * r, 2 * r, LV_RADIUS_CIRCLE); }

/// One section of the left card: its title, then the word on the left and the value on the right.
void section(lv_obj_t* card, int top, const char* title, lv_obj_t** word, lv_obj_t** value) {
    constexpr int padL = size::accentEdge + 18, padR = 18;
    onBaseline(label(card, font::title(), muted(), title), padL, top + 14);
    *word = label(card, font::heading(), ink(), "");
    onBaseline(*word, padL, top + 62);
    if (value) {
        *value = label(card, font::value(), ink(), "");
        lv_obj_set_width(*value, kLeftW - padL - padR);
        lv_obj_set_style_text_align(*value, LV_TEXT_ALIGN_RIGHT, 0);
        onBaseline(*value, padL, top + 62);
    }
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBack) {
    back = std::move(onBack);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Level", muted(), [](lv_event_t*) { if (back) back(); });

    // Left: the numbers, three sections split by hairlines.
    lv_obj_t* left = ui::edgedPanel(scr, kM, kTop, kLeftW, kH, muted());
    const int third = kH / 3;
    section(left, 14, "HEAD TO FOOT", &headWord, &headValue);
    filled(left, size::accentEdge + 18, third, kLeftW - size::accentEdge - 36, 1, 0, cardEdge());
    section(left, third + 14, "FRONT TO BACK", &endsWord, &endsValue);
    filled(left, size::accentEdge + 18, 2 * third, kLeftW - size::accentEdge - 36, 1, 0, cardEdge());
    section(left, 2 * third + 14, "BLOCKS", &blocks, nullptr);

    // Right: the van from above.
    lv_obj_t* right = ui::panel(scr, kRightX, kTop, kRightW, kH);
    outlined(right, 128, 320, 210, 68, 18, cardEdge(), 3);                    // the cab
    lv_obj_t* body = outlined(right, 118, 46, 230, 300, 18, cardEdge(), 3);  // the body, over the cab's top
    lv_obj_set_style_bg_color(body, card(), 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
    // Tires: the rear at the top, the front at the bottom; the driver side on the right.
    const int tireX[kTires] = {346, 346, 100, 100}, tireY[kTires] = {290, 80, 290, 80};
    const int badgeX[kTires] = {372, 372, 50, 50};
    for (int t = 0; t < kTires; t++) {
        filled(right, tireX[t], tireY[t], 20, 44, 6, cardEdge());
        Badge& b = badges[t];
        b.box = shape(right, badgeX[t], tireY[t] - 4, 44, 52, 12);
        b.num = label(b.box, font::word(), muted(), "–");
        lv_obj_center(b.num);
    }
    // The bubble level: rings at 1° and 2°, cross hairs, the centre mark, and the bubble.
    lv_obj_t* ring = circle(right, kCx, kCy, kRing);
    lv_obj_set_style_bg_color(ring, background(), 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ring, cardEdge(), 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_t* inner = circle(right, kCx, kCy, kRing / 2);
    lv_obj_set_style_border_color(inner, cardEdge(), 0);
    lv_obj_set_style_border_width(inner, 2, 0);
    filled(right, kCx - kRing, kCy - 1, 2 * kRing, 2, 0, cardEdge());
    filled(right, kCx - 1, kCy - kRing, 2, 2 * kRing, 0, cardEdge());
    lv_obj_t* mark = circle(right, kCx, kCy, 5);
    lv_obj_set_style_border_color(mark, muted(), 0);
    lv_obj_set_style_border_width(mark, 2, 0);
    bubble = filled(right, kCx - kBubble, kCy - kBubble, 2 * kBubble, 2 * kBubble, LV_RADIUS_CIRCLE, muted());
}

void apply(const LevelPage& p, const ui::Status& s) {
    bar.apply(s);
    text(headWord, p.headWord);
    textColour(headWord, p.known && p.headLevel ? forest() : ink());
    text(headValue, p.headValue);
    text(endsWord, p.endsWord);
    textColour(endsWord, p.known && p.endsLevel ? forest() : ink());
    text(endsValue, p.endsValue);
    text(blocks, p.blocks);

    // Each tire's stack: its height on a teak tint, or a dash in an outline when it stays on the ground.
    for (int t = 0; t < kTires; t++) {
        const int n = p.known ? p.plan.layers[t] : 0;
        Badge& b = badges[t];
        if (b.shown == n) continue;
        b.shown = n;
        text(b.num, n ? std::to_string(n) : "–");
        textColour(b.num, n ? ink() : muted());
        lv_obj_set_style_bg_color(b.box, teak(), 0);
        lv_obj_set_style_bg_opa(b.box, n ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(b.box, cardEdge(), 0);
        lv_obj_set_style_border_width(b.box, n ? 0 : 2, 0);
    }

    // The bubble drifts to the high side: right for head up, up (toward the doors) for the rear up;
    // 2° reaches the outer ring, and past that it stays inside it.
    double dx = p.known ? p.plan.headUp / kRingDeg * kRing : 0, dy = p.known ? -p.plan.rearUp / kRingDeg * kRing : 0;
    const double reach = kRing - kBubble;
    if (const double m = std::hypot(dx, dy); m > reach) dx *= reach / m, dy *= reach / m;
    const int x = kCx - kBubble + int(std::lround(dx)), y = kCy - kBubble + int(std::lround(dy));
    if (lv_obj_get_x(bubble) != x || lv_obj_get_y(bubble) != y) lv_obj_set_pos(bubble, x, y);
    ui::shown(bubble, p.known);
}

}  // namespace hub::levelpage
