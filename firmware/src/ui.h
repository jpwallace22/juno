#pragma once
// The hub screen's building blocks, in the design system's shape (docs/DESIGN.md, theme.h): the card,
// its meter and sparkline, and the status bar. Pages lay them out; the view model (lib/core
// dashboard.h) says what they show. Screen task only. Waveshare build only.
#include <lvgl.h>

#include <array>
#include <string>

#include "dashboard.h"
#include "hold.h"

namespace hub::ui {

// ---- Plain helpers. Setting a label's text or a colour, even to the same value, makes LVGL redraw,
// so each compares first.

lv_obj_t* panel(lv_obj_t* parent, int x, int y, int w, int h);  // a card's background
/// A card with its accent edge in `tint`, down its left side and following its rounded corners.
lv_obj_t* edgedPanel(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t tint);
void edgeColour(lv_obj_t* edgedPanel, lv_color_t c);  // redraws only if it changed
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t colour, const char* text = "");
/// Places a label so its text sits on `baseline` (y in the parent), the way type is aligned.
void onBaseline(lv_obj_t* label, int x, int baseline);
void text(lv_obj_t* label, const std::string& s);
void textColour(lv_obj_t* o, lv_color_t c);
void bgColour(lv_obj_t* o, lv_color_t c);
void shown(lv_obj_t* o, bool on);

/// Pressing in: while pressed the object's background shrinks by `shrink` px a side, over 80 ms each
/// way. Drawn directly (a scale would draw it off-screen first, every frame).
void pressable(lv_obj_t* o, int shrink = 3);

/// Makes `b` a - or + button (`by`: -1 or 1): a tap is one step, holding it down repeats (lib/core hold.h) until
/// it's let go or the finger slides off. `held`: from holding, not a tap; `big`: a big step.
using OnStep = void (*)(int by, bool big, bool held);
void stepButton(lv_obj_t* b, Hold::Kind kind, int by, OnStep onStep);
bool holding();  // a step button is down: nothing is sent yet
void letGo();    // the button that's down no longer means anything

/// A reading's status dot, in the card's colour: filled while live, an outline once stale.
void statusDot(lv_obj_t* dot, lv_color_t colour, bool live);

/// A device's colour by its id (the hub's notification groups): the cards' tints.
lv_color_t deviceColour(const std::string& id);

/// The colour of a value in `tone` (normal and good: ink).
lv_color_t toneColour(Tone t);

/// A 24-hour line with a faint area under it. Unknown points (no history yet) leave a gap.
class Sparkline {
public:
    struct Scale {
        int minSpan;    // the y range is at least this wide (in the series' units), so noise stays flat
        bool fromZero;  // the y range starts at 0 (solar)
        bool steps = false;  // each value held until the next (the fan's speed), not joined by slopes
    };
    void build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, Scale scale);
    void set(const Series& s);  // redraws only if the points changed

private:
    static void draw(lv_event_t* e);
    lv_obj_t* obj_ = nullptr;
    lv_color_t colour_{};
    Scale scale_{};
    std::array<int16_t, 48> points_{};
    size_t count_ = 0;
    std::array<lv_point_precise_t, 96> line_{};  // kept here: LVGL draws from it after the event returns
};

/// A page's reading: its status dot and, once stale, its age, against the right edge.
class Freshness {
public:
    void build(lv_obj_t* parent, int right, int titleBaseline, lv_color_t colour);
    void apply(bool heard, bool stale, const std::string& age);

private:
    lv_obj_t *dot_ = nullptr, *age_ = nullptr;
    lv_color_t colour_{};
};

/// A device card: icon and title in its colour, an accent edge, the status dot and age; the value
/// with its unit; a detail line; and a meter and/or sparkline if it has them.
class Card {
public:
    enum class Size { hero, tile };
    struct Spec {
        const char* icon;
        const char* title;
        lv_color_t tint;
        Size size = Size::tile;
        bool meter = false;
        bool sparkline = false;
        Sparkline::Scale scale{};
        bool opens = false;  // tapping opens a page: a chevron in the header
        bool subLine = false;  // a second detail line under the first (Cell::subLeft/subRight)
    };
    void build(lv_obj_t* parent, int x, int y, int w, int h, const Spec& spec);
    void apply(const Cell& c, const Series* day = nullptr);
    lv_obj_t* obj() const { return box_; }

private:
    Spec spec_{};
    int w_ = 0;
    const lv_font_t* valueFont_ = nullptr;
    lv_obj_t *box_ = nullptr, *dot_ = nullptr, *age_ = nullptr, *value_ = nullptr,
             *unit_ = nullptr, *left_ = nullptr, *right_ = nullptr, *meterFill_ = nullptr,
             *warnIcon_ = nullptr, *warnText_ = nullptr,
             *subWord_ = nullptr, *subLeft_ = nullptr, *subRight_ = nullptr;
    bool rightOnValueLine_ = false;  // a meter tile's one detail sits on the value's line
    int meterW_ = 0, valueX_ = 0, valueBase_ = 0;
    Sparkline spark_;
};

/// The top bar: the clock and date on the left (or a back button, on a page), the server link on the right.
struct Status {
    enum class Link { online, connecting, offline, bench };
    std::string clock, date;  // empty: no clock yet
    Link link = Link::offline;
};
class StatusBar {
public:
    /// `back`: a page's title, drawn as a back button in `tint` that calls `onBack`; null for the dashboard.
    /// `onBell`: the dashboard's bell (the notifications page), after the link. `onLevel`: the level icon
    /// (the Level page), before the bell.
    void build(lv_obj_t* parent, const char* back = nullptr, lv_color_t tint = {}, lv_event_cb_t onBack = nullptr,
               lv_event_cb_t onBell = nullptr, lv_event_cb_t onLevel = nullptr);
    void apply(const Status& s);

private:
    lv_obj_t *clock_ = nullptr, *date_ = nullptr, *icon_ = nullptr, *link_ = nullptr;
};

/// The page frame: everything below the status bar.
constexpr int kTop = 46;

}  // namespace hub::ui
