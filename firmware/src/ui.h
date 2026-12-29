#pragma once
// The hub screen's building blocks, in the design system's shape (docs/DESIGN.md, theme.h): the cards,
// the heater's and fan's state, the sparkline and the status bar. Pages lay them out; the view model (lib/core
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
lv_obj_t* plain(lv_obj_t* parent);                              // nothing drawn, no taps, no scrolling: a group
lv_obj_t* rect(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t c, int radius);
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t colour, const char* text = "");
/// Places a label so its text sits on `baseline` (y in the parent), the way type is aligned.
void onBaseline(lv_obj_t* label, int x, int baseline);
/// The same, ending at `right`.
void endsAt(lv_obj_t* label, int right, int baseline);
void text(lv_obj_t* label, const std::string& s);
void textColour(lv_obj_t* o, lv_color_t c);
void bgColour(lv_obj_t* o, lv_color_t c);
void borderColour(lv_obj_t* o, lv_color_t c);
void faded(lv_obj_t* group, bool on);  // an old reading, with everything in it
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
        int minSpan{};       // the y range is at least this wide (in the series' units), so noise stays flat
        bool fromZero{};     // the y range starts at 0 (solar)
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

/// The right end of a title: a reading's dot and, once it's old, its age; before them a small note, after them a
/// chevron on what opens a page.
class Freshness {
public:
    void build(lv_obj_t* parent, int right, int titleBaseline, lv_color_t colour, bool opens = false);
    void apply(bool heard, bool stale, const std::string& age);
    void tint(lv_color_t dot, lv_color_t text);
    void note(const std::string& s);

private:
    lv_obj_t *dot_ = nullptr, *age_ = nullptr, *note_ = nullptr, *chevron_ = nullptr;
    lv_color_t colour_{};
};

/// A device card: icon and title in its colour, the dot and age; the value with its unit, a chart beside it, and a
/// detail line or a meter. A fault outlines the card and takes the detail line's place.
class Card {
public:
    struct Spec {
        const char* icon{};
        const char* title{};
        lv_color_t tint;
        bool meter = false;
        int chart = 0;  // its width; 0: none
        Sparkline::Scale scale{};
    };
    static constexpr int kH = 134;
    void build(lv_obj_t* parent, int x, int y, int w, const Spec& spec);
    void apply(const Cell& c, const Series* day = nullptr);

private:
    Spec spec_{};
    lv_obj_t *box_ = nullptr, *body_ = nullptr, *value_ = nullptr, *unit_ = nullptr, *left_ = nullptr,
             *right_ = nullptr, *meterFill_ = nullptr, *warnIcon_ = nullptr;
    int meterW_ = 0, w_ = 0;
    Freshness fresh_;
    Sparkline spark_;
};

/// The heater's, the fan's or Space Beam's state, readable from across the van: solid in its colour while it runs, outlined while
/// it waits, grey while it's off, outlined in rust when something went wrong. A dashboard card or the top of a page.
class StateBox {
public:
    struct Spec {
        const char* icon{};
        const char* title{};
        lv_color_t tint, pressed, track;
        bool page = false;     // the top of its page: larger, no bar (the controls are beside it), and it doesn't open
        bool figures = false;  // Space Beam's card: two figures beside the word, two under it
    };
    static constexpr int kPageH = 142;
    void build(lv_obj_t* parent, int x, int y, int w, const Spec& spec);
    void apply(const StateCard& c, const std::string& note = "");
    void apply(const SpaceBeamCard& c);
    lv_obj_t* obj() const { return box_; }

private:
    Spec spec_{};
    int w_ = 0;
    lv_obj_t *box_ = nullptr, *icon_ = nullptr, *title_ = nullptr, *body_ = nullptr, *word_ = nullptr, *line_ = nullptr,
             *note_ = nullptr, *bar_ = nullptr, *fill_ = nullptr;
    lv_obj_t *used_ = nullptr, *limit_ = nullptr, *left_ = nullptr, *right_ = nullptr;  // `figures`
    lv_color_t pressed_{};
    int noteAt_ = -1;  // where the small line was last put
    Freshness fresh_;
};

/// The inside temperature with 24 hours of something under it, below a page's state box.
class InsideBlock {
public:
    void build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t chart, Sparkline::Scale scale);
    void apply(const Cell& inside, const Series& day, const std::string& under, const std::string& span, bool dayOld);

private:
    lv_obj_t *value_ = nullptr, *day_ = nullptr, *under_ = nullptr, *span_ = nullptr;
    Freshness fresh_;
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
    /// `onSettings`: the dashboard's gear, after the link. `onLevel`: the level icon (the Level page), before it.
    void build(lv_obj_t* parent, const char* back = nullptr, lv_color_t tint = {}, lv_event_cb_t onBack = nullptr,
               lv_event_cb_t onSettings = nullptr, lv_event_cb_t onLevel = nullptr);
    void apply(const Status& s);

private:
    lv_obj_t *clock_ = nullptr, *date_ = nullptr, *icon_ = nullptr, *link_ = nullptr;
};

/// A spirit level, `w` wide (no such icon in the icon font), centred in `parent`.
void vial(lv_obj_t* parent, int w);

/// The page frame: everything below the status bar.
constexpr int kTop = 46;

}  // namespace hub::ui
