#pragma once
// The hub screen's building blocks, in the design system's shape (docs/DESIGN.md, theme.h): the cards,
// the heater's and fan's state, the sparkline and the status bar. Pages lay them out; the view model (lib/core
// dashboard.h) says what they show. Screen task only. Waveshare build only.
#include <lvgl.h>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "dashboard.h"
#include "graph_touch.h"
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
void fillFaded(lv_obj_t* o, bool on);  // its background alone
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
/// A backdrop's, by the same: `own` unless it's low or critical.
lv_color_t toneFill(Tone t, lv_color_t own);

/// A finger on a graph: a line at the reading nearest to it, a dot where that meets the graph, and the value and time in a
/// pill above. Any graph can have it: it says where its readings are and what to write (lib/core graph_touch). One at a time
/// on the whole screen, gone 5 s after the finger lifts or at a touch anywhere else.
class GraphTouch {
public:
    struct Point {
        int x = 0, foot = 0;     // where the line stands and ends, in the graph's own pixels
        std::optional<int> dot;  // none: no reading there, or a bar
        std::string value, when;
    };
    struct Graph {
        lv_obj_t* obj = nullptr;
        lv_color_t colour{};
        std::function<int(double across)> at;  // the reading there (0 left, 1 right); -1: nothing to show
        std::function<Point(int)> point;
        std::function<void(bool on)> marked;  // may be empty: what gives way to the pill
    };
    /// `area`: where a finger counts. It may be larger than the graph.
    void build(lv_obj_t* area, Graph g);
    int at() const;  // the reading marked, or -1
    void refresh();  // the graph's readings changed
    static void clear();

private:
    void follow();
    void place(int at);
    friend struct Mark;
    lv_obj_t* area_ = nullptr;
    Graph graph_;
};

/// A 24-hour line with a faint area under it. Unknown points (no history yet) leave a gap.
class Sparkline {
public:
    struct Scale {
        int minSpan{};       // the y range is at least this wide (in the series' units), so noise stays flat
        bool fromZero{};     // the y range starts at 0 (solar)
        bool steps = false;  // each value held until the next (the fan's speed), not joined by slopes
    };
    void build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, Scale scale);
    /// Says what's under a finger on `area` (GraphTouch).
    void touchable(lv_obj_t* area, graph::Shows shows, std::function<void(bool)> marked = {});
    void set(const Series& s);  // redraws only if the points changed

private:
    static void draw(lv_event_t* e);
    /// Where the points go in the object; nothing to draw without two of them and a reading.
    struct Plot {
        int lo, hi, w, h, last;
        int x(size_t i) const { return int(i) * w / last; }
        int y(int v) const { return h + 1 - (v - lo) * h / (hi - lo); }
    };
    std::optional<Plot> plot() const;
    GraphTouch touch_;
    int64_t endsAt_ = 0;
    lv_obj_t* obj_ = nullptr;
    lv_color_t colour_{};
    Scale scale_{};
    std::array<int16_t, 48> points_{};
    size_t count_ = 0;
};

/// A day as a shape, painted one of two ways. `cover`: what's over the line, in the ground's colour, so whatever is under this
/// object shows below it. `fill`: what's under the line. Both keep inside a card's round bottom corners
/// (`radius`). Made of plain rectangles and
/// one triangle a step, with no seams and nothing see-through: cheap to draw.
class Skyline {
public:
    /// Where its lowest and highest readings stand, in pixels from the top.
    struct Band {
        int lowY = 0, highY = 0;
    };
    enum class Paint { cover, fill };
    void build(lv_obj_t* parent, int x, int y, int w, int h, Paint paint, lv_color_t c, Band band, int radius = 0);
    void line(lv_color_t c, int width);  // along the top; none unless set
    /// Lowest and highest from the points, as a Sparkline's.
    void set(const std::vector<int16_t>& points, Sparkline::Scale scale);
    /// From 0 to `top`.
    void set(const std::vector<int16_t>& points, int top);
    /// The latest reading's place in the object; none: nothing to draw.
    std::optional<lv_point_t> latest() const;
    void faded(bool on);  // the line and what's under it; the cover stays solid
    lv_obj_t* obj() const { return obj_; }

private:
    void set(const std::vector<int16_t>& points, int lo, int hi);
    static void draw(lv_event_t* e);
    lv_point_t at(size_t i) const;
    lv_obj_t* obj_ = nullptr;
    Paint paint_ = Paint::cover;
    lv_color_t colour_{}, lineColour_{};
    bool faded_ = false;
    int radius_ = 0, lineWidth_ = 0, w_ = 0, lo_ = 0, hi_ = 1;
    Band band_;
    std::vector<int16_t> points_;
};

/// What's behind a card's words: its reading, as a level (from the left, as the battery; from the bottom, as a tank) or a day.
/// Build it first in the card: the rest goes over it. It keeps inside the card's round corners.
class Backdrop {
public:
    enum class Kind { none, across, up, day, sun };
    void build(lv_obj_t* box, int w, int h, Kind kind, lv_color_t c, Sparkline::Scale scale = {});
    void level(int percent, lv_color_t c);  // under 0: none
    void day(const std::vector<int16_t>& points);
    void solar(const SolarToday& today);
    void faded(bool on);

private:
    Kind kind_ = Kind::none;
    Sparkline::Scale scale_{};
    int w_ = 0, h_ = 0;
    lv_obj_t *window_ = nullptr, *paper_ = nullptr;  // a level: the whole card in its colour, and the part that shows
    Skyline sky_;
};

/// A bar for each day of the billing month, with room for the days still to come. A finger picks out one.
class DayBars {
public:
    void build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t colour, std::function<void(bool)> marked);
    void set(const std::vector<float>& days, int length, double high, int64_t startsAt);

private:
    static void draw(lv_event_t* e);
    struct Bar {
        int x1, x2, height;
    };
    Bar bar(size_t i) const;
    void invalidate(int i);
    int lit_ = -1;  // the bar last picked out
    lv_obj_t* obj_ = nullptr;
    lv_color_t colour_{};
    std::vector<float> days_;
    int length_ = 0;
    double high_ = 0;
    int64_t startsAt_ = 0;
    GraphTouch touch_;
};

/// A dashboard card that turns into its graph while a finger is on it: the graph as wide as the card, with its times under
/// it. The card's own is too small for a finger. Build it last: it covers the rest.
class CardGraph {
public:
    struct Frame {
        int w = 0, h = 0, left = 0, right = 0, top = 0, height = 0,
            foot = 0;   // inside the card's edge; `foot`: the times' baseline
        int times = 0;  // how many
        lv_color_t ground{};
        int radius = 0;
    };
    void build(lv_obj_t* box, const Frame& f, lv_color_t colour, Sparkline::Scale scale, graph::Shows shows);
    void apply(const Series& s, bool stale);

private:
    lv_obj_t* cover_ = nullptr;
    Sparkline spark_;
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

/// A device card: icon and title in its colour, the dot and age; the value with its unit, and a detail line, over its
/// backdrop. A fault outlines the card and takes the detail line's place.
class Card {
public:
    struct Spec {
        const char* icon{};
        const char* title{};
        lv_color_t tint;
        lv_color_t fill;  // the backdrop's
        Backdrop::Kind backdrop = Backdrop::Kind::none;
        Sparkline::Scale scale{};  // its graph's, and the backdrop's
        graph::Shows shows{};
    };
    static constexpr int kH = 134;
    void build(lv_obj_t* parent, int x, int y, int w, const Spec& spec);
    /// `day`: what a finger on the card shows. `sun`: solar's backdrop.
    void apply(const Cell& c, const Series* day = nullptr, const SolarToday* sun = nullptr);

private:
    Spec spec_{};
    lv_obj_t *box_ = nullptr, *body_ = nullptr, *value_ = nullptr, *unit_ = nullptr, *left_ = nullptr,
             *right_ = nullptr, *warnIcon_ = nullptr;
    int w_ = 0;
    Freshness fresh_;
    Backdrop back_;
    CardGraph graph_;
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
    void build(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t chart, Sparkline::Scale scale,
               graph::Shows shows);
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
