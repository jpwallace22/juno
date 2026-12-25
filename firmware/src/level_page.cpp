#include "level_page.h"

#include <esp_heap_caps.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "pictures.h"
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

constexpr int kM = size::screenMargin, kG = size::cardGap, kTop = ui::kTop, kH = 480 - kG - kTop;
constexpr int kSceneW = 300, kSceneH = (kH - kG) / 2, kRightX = kM + kSceneW + kG, kRightW = 800 - kM - kRightX;

// ---- Pictures: packed in flash, unpacked once into PSRAM

/// `solid`: no see-through parts, so no alpha is kept. Without the memory the picture is left out, not the page.
lv_image_dsc_t unpack(const pictures::Packed& p, bool solid = false) {
    lv_image_dsc_t d = {};
    const size_t n = size_t(p.w) * p.h, bytes = n * (solid ? 2 : 3);
    auto* px = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    if (!px) return d;
    auto* colour = reinterpret_cast<uint16_t*>(px);
    uint8_t* alpha = px + n * 2;
    size_t at = 0;
    for (size_t i = 0; i < p.count; i++) {
        const uint16_t* run = p.runs + i * 3;
        for (int k = 0; k < run[0] && at < n; k++, at++) {
            colour[at] = run[1];
            if (!solid) alpha[at] = uint8_t(run[2]);
        }
    }
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = solid ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_RGB565A8;
    d.header.w = p.w, d.header.h = p.h, d.header.stride = p.w * 2;
    d.data_size = bytes, d.data = px;
    return d;
}

lv_obj_t* picture(lv_obj_t* parent, const lv_image_dsc_t& d, int x, int y) {
    lv_obj_t* i = lv_image_create(parent);
    if (d.data) lv_image_set_src(i, &d);
    lv_obj_set_pos(i, x, y);
    return i;
}

/// Square pictures in a round-cornered card: the corners painted over in the screen's colour, then the card's edge.
lv_obj_t* frame(lv_obj_t* parent, int w, int h) {
    lv_obj_t* corners = ui::plain(parent);
    constexpr int r = size::cardRadius;
    lv_obj_set_pos(corners, -r, -r);
    lv_obj_set_size(corners, w + 2 * r, h + 2 * r);
    lv_obj_set_style_radius(corners, 2 * r, 0);
    lv_obj_set_style_border_width(corners, r, 0);
    lv_obj_set_style_border_color(corners, background(), 0);
    lv_obj_t* edge = ui::plain(parent);
    lv_obj_set_size(edge, w, h);
    lv_obj_set_style_radius(edge, r, 0);
    lv_obj_set_style_border_width(edge, 2, 0);
    lv_obj_set_style_border_color(edge, cardEdge(), 0);
    return edge;
}

// ---- The van on its slope, from the side (front to back) and from the front (head to foot)

/// The drawing leans further than the van does, so a small lean shows; the number is the true one. Tenths of a degree.
int drawnLean(double degrees, bool flat) {
    if (flat) return 0;
    return int(std::lround(std::copysign(std::min(13.0, 2.5 + std::fabs(degrees) * 4), degrees) * 10));
}

struct Scene {
    lv_image_dsc_t scenery, van, lamp, fire;
    int standX{}, standY = 169;  // where the van stands, and what the ground turns about
    int vanX{}, vanY{};          // that point in the van's picture
    int lampX{}, lampY{};        // the lamps' corner in it
    int lean = 0;
    bool lit = false;
    lv_obj_t *box{}, *edge{}, *value{}, *word{};

    void image(lv_layer_t* layer, const lv_image_dsc_t& src, int x, int y, int pivotX, int pivotY) const {
        if (!src.data) return;
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = &src;
        d.rotation = lean;
        d.pivot = {pivotX, pivotY};
        d.antialias = 1;
        const lv_area_t a = {x, y, x + src.header.w - 1, y + src.header.h - 1};
        lv_draw_image(layer, &d, &a);
    }
    void draw(lv_event_t* e) const {
        lv_layer_t* layer = lv_event_get_layer(e);
        lv_area_t a;
        lv_obj_get_coords(box, &a);
        const int px = a.x1 + standX, py = a.y1 + standY;
        const double t = lean / 10.0 * M_PI / 180, c = std::cos(t), s = std::sin(t);
        // The ground: one triangle, so big that only its top edge is in the card.
        constexpr int far = 600;
        lv_draw_triangle_dsc_t g;
        lv_draw_triangle_dsc_init(&g);
        g.color = ground();
        g.p[0] = {lv_value_precise_t(px - far * c), lv_value_precise_t(py - far * s)};
        g.p[1] = {lv_value_precise_t(px + far * c), lv_value_precise_t(py + far * s)};
        g.p[2] = {lv_value_precise_t(px - 2 * far * s), lv_value_precise_t(py + 2 * far * c)};
        lv_draw_triangle(layer, &g);
        lv_draw_line_dsc_t l;
        lv_draw_line_dsc_init(&l);
        l.color = forest(), l.width = 2;
        l.p1 = {g.p[0].x, g.p[0].y + 1}, l.p2 = {g.p[1].x, g.p[1].y + 1};
        lv_draw_line(layer, &l);

        image(layer, van, px - vanX, py - vanY, vanX, vanY);
        if (!lit) return;
        image(layer, lamp, px - vanX + lampX, py - vanY + lampY, vanX - lampX, vanY - lampY);
        image(layer, fire, px + 119, py - 36, 0, 0);  // only when level, so never turned
    }
    void build(lv_obj_t* scr, int y, const char* title, const char* left, const char* right) {
        box = ui::plain(scr);
        lv_obj_set_pos(box, kM, y);
        lv_obj_set_size(box, kSceneW, kSceneH);
        picture(box, scenery, 0, 0);
        lv_obj_t* drawn = ui::plain(box);
        lv_obj_set_size(drawn, kSceneW, kSceneH);
        lv_obj_add_event_cb(
            drawn, [](lv_event_t* e) { static_cast<Scene*>(lv_event_get_user_data(e))->draw(e); }, LV_EVENT_DRAW_MAIN,
            this);
        edge = frame(box, kSceneW, kSceneH);
        onBaseline(label(box, font::title(), muted(), title), 18, 29);
        value = label(box, font::word(), ink());
        onBaseline(value, 18, 65);
        word = label(box, font::body(), ink());
        onBaseline(label(box, font::title(), ink(), left), 18, 194);
        ui::endsAt(label(box, font::title(), ink(), right), kSceneW - 18, 194);
    }
    void apply(bool known, bool flat, bool level, double turn, const std::string& w, const std::string& degrees) {
        const lv_font_t* f = degrees.empty() ? font::heading() : font::body();
        if (lv_obj_get_style_text_font(word, LV_PART_MAIN) != f) lv_obj_set_style_text_font(word, f, 0);
        text(value, degrees), text(word, w);
        lv_obj_update_layout(value);
        onBaseline(word, 18 + (degrees.empty() ? 0 : lv_obj_get_width(value) + 10), 65);
        textColour(word, !known ? muted() : flat ? forest() : ink());
        ui::borderColour(edge, known && flat ? forest() : cardEdge());
        const int now = known ? drawnLean(turn, flat) : 0;
        if (now == lean && level == lit) return;  // turning a picture is the hub's heaviest drawing: only on a change
        lean = now, lit = level;
        lv_obj_invalidate(box);
    }
} ends, head;

// ---- From above: the front at the bottom, the driver on the right, as you stand at the screen

struct TireView {
    lv_obj_t *tire{}, *card{}, *count{}, *stack[6]{};
    int shown = -1;
} tires[kTires];
lv_obj_t *panel, *sides[4], *bigWord, *check, *topLamps;
lv_image_dsc_t vanTop, lampTop;
int wasLevel = -1;

void buildAbove(lv_obj_t* scr) {
    panel = ui::rect(scr, kRightX, kTop, kRightW, kH, card(), size::cardRadius);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, cardEdge(), 0);
    for (int t = 0; t < kTires; t++) {
        const bool driver = t == driverFront || t == driverRear, front = t == driverFront || t == passengerFront;
        TireView& v = tires[t];
        v.tire = ui::rect(panel, driver ? 290 : 138, front ? 274 : 78, 34, 70, rubber(), 11);
        lv_obj_set_style_border_width(v.tire, 4, 0);
        lv_obj_set_style_border_color(v.tire, tireEdge(), 0);
        v.card = ui::rect(panel, driver ? 334 : 20, front ? 267 : 71, 108, 84, teak(), 16);
        for (auto [l, base, font] :
             {std::tuple{&v.count, 46, font::value()}, {static_cast<lv_obj_t**>(nullptr), 63, font::title()}}) {
            lv_obj_t* o = label(v.card, font, background(), "high");
            lv_obj_set_width(o, 40);
            lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
            onBaseline(o, 8, base);
            if (l) *l = o;
        }
        for (int i = 0; i < 6; i++) v.stack[i] = ui::rect(v.card, 58, 10 + 55 - i * 21 / 2, 38, 8, background(), 2);
        ui::shown(v.card, false);
    }
    vanTop = unpack(pictures::vanTop), lampTop = unpack(pictures::lampTop);
    picture(panel, vanTop, 130, 32);
    topLamps = picture(panel, lampTop, 160, 352);

    const char* names[] = {"Back", "Front", "Passenger", "Driver"};
    const int base[] = {27, 403, 211, 211};
    for (int i = 0; i < 4; i++) {
        sides[i] = label(panel, font::title(), muted(), names[i]);
        i == 3 ? ui::endsAt(sides[i], kRightW - 4 - 20, base[i]) : onBaseline(sides[i], 20, base[i]);
    }
    bigWord = label(panel, font::value(), background(), "Level");
    onBaseline(bigWord, 20, 218);
    static const lv_point_precise_t mark[] = {{47, 14}, {21, 40}, {9, 28}};
    check = lv_line_create(panel);
    lv_line_set_points(check, mark, 3);
    lv_obj_set_pos(check, 358, 178);
    lv_obj_set_style_line_color(check, background(), 0);
    lv_obj_set_style_line_width(check, 7, 0);
    lv_obj_set_style_line_rounded(check, true, 0);
}

void applyAbove(const LevelPage& p, bool level) {
    for (int t = 0; t < kTires; t++) {
        const int n = p.known ? p.plan.layers[t] : 0;
        TireView& v = tires[t];
        if (v.shown == n && wasLevel == int(level)) continue;
        v.shown = n;
        ui::bgColour(v.tire, n ? teak() : rubber());
        ui::borderColour(v.tire, n || level ? outline() : tireEdge());
        text(v.count, std::to_string(n));
        for (int i = 0; i < 6; i++) ui::shown(v.stack[i], i < n);
        ui::shown(v.card, n > 0);
    }
    if (wasLevel == int(level)) return;
    wasLevel = level;
    ui::bgColour(panel, level ? forest() : card());
    ui::borderColour(panel, level ? forest() : cardEdge());
    for (lv_obj_t* l : sides) textColour(l, level ? background() : muted());
    ui::shown(sides[2], !level), ui::shown(sides[3], !level);
    ui::shown(bigWord, level), ui::shown(check, level), ui::shown(topLamps, level);
}
}  // namespace

void build(lv_obj_t* scr, std::function<void()> onBack) {
    back = std::move(onBack);
    lv_obj_set_style_bg_color(scr, background(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    bar.build(scr, "Level", ink(), [](lv_event_t*) {
        if (back) back();
    });

    ends.scenery = unpack(pictures::sceneryEnds, true), ends.van = unpack(pictures::vanSide);
    ends.lamp = unpack(pictures::lampSide), ends.fire = unpack(pictures::fire);
    ends.standX = 124, ends.vanX = 75, ends.vanY = 79, ends.lampX = 130, ends.lampY = 37;
    ends.build(scr, kTop, "Front to back", "Back", "Front");

    head.scenery = unpack(pictures::sceneryHead, true), head.van = unpack(pictures::vanFront);
    head.lamp = unpack(pictures::lampFront), head.fire = {};
    head.standX = 188, head.vanX = 51, head.vanY = 91, head.lampX = 9, head.lampY = 46;
    head.build(scr, kTop + kSceneH + kG, "Head to foot", "Feet", "Head");

    buildAbove(scr);
    apply({}, {});
}

void apply(const LevelPage& p, const ui::Status& s) {
    bar.apply(s);
    const bool level = p.known && p.headLevel && p.endsLevel;
    ends.apply(p.known, p.endsLevel, level, p.plan.rearUp, p.endsWord, p.endsValue);
    head.apply(p.known, p.headLevel, level, -p.plan.headUp, p.headWord, p.headValue);
    applyAbove(p, level);
}

}  // namespace hub::levelpage
