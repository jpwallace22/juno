// The roof fan (lib/core fan.h) against a simulated one: every change of mode, interrupted at every step,
// through lost connections, restarts and power cuts. docs/HUB.md, "Roof fan" is the behaviour under test.
#include <unity.h>

#include <cstdio>

#include "sim_fan.h"

using namespace sim;
using fan::Answer;
using fan::Request;

void setUp() {}
void tearDown() {}

constexpr Mode kModes[] = {Mode::off, Mode::vent, Mode::automatic, Mode::manual};
const char* name(Mode m) {
    return m == Mode::off ? "off" : m == Mode::vent ? "vent" : m == Mode::manual ? "manual" : "auto";
}

char why[200];
#define CHECK(cond, ...)                            \
    do {                                            \
        if (!(cond)) {                              \
            snprintf(why, sizeof why, __VA_ARGS__); \
            TEST_FAIL_MESSAGE(why);                 \
        }                                           \
    } while (0)

/// What's shown is what the fan is doing.
void agrees(const Van& v, const char* when) {
    const fan::View s = v.hub.view(v.now);
    CHECK(s.known && s.mode == v.f.mode(), "%s: shows %s, fan is %s", when, name(s.mode), name(v.f.mode()));
    CHECK(s.running == v.f.on, "%s: shows running %d, fan %d", when, s.running, v.f.on);
    CHECK(s.lidOpen == v.f.lidOpen, "%s: shows lid %d, fan %d (%s)", when, s.lidOpen, v.f.lidOpen, name(s.mode));
    CHECK(s.speed == (v.f.on ? v.f.speed : 0), "%s: shows speed %d, fan %d", when, s.speed, v.f.on ? v.f.speed : 0);
    if (v.f.on) CHECK(s.airOut == v.f.airOut, "%s: shows air out %d, fan %d", when, s.airOut, v.f.airOut);
    if (v.f.autoOn) CHECK(s.setTemp == v.f.setTemp, "%s: shows set %d, fan %d", when, s.setTemp, v.f.setTemp);
}

/// A van already in a mode.
Van in(Mode m, double cabinF = 90) {
    Van v;
    v.f.cabinF = cabinF;
    v.run(3 * kSecond);
    if (m != Mode::off) TEST_ASSERT_TRUE(v.ask(m) == Answer::accepted);
    CHECK(v.finish(), "never settled in %s", name(m));
    CHECK(v.f.mode() == m, "asked for %s, fan is %s", name(m), name(v.f.mode()));
    return v;
}
Request speed(int n) {
    Request q;
    q.speed = n;
    return q;
}
Request air(bool out) {
    Request q;
    q.airOut = out;
    return q;
}
Request lid(bool open) {
    Request q;
    q.lidOpen = open;
    return q;
}
Request temp(int f) {
    Request q;
    q.setTemp = f;
    return q;
}
Request timer(int min) {
    Request q;
    q.timerMin = min;
    return q;
}
Request resync() {
    Request q;
    q.resync = true;
    return q;
}

// ---- Modes

void test_every_mode_to_every_other() {
    for (double cabin : {90.0, 60.0})
        for (Mode from : kModes)
            for (Mode to : kModes) {
                Van v = in(from, cabin);
                v.ask(to);
                char w[60];
                snprintf(w, sizeof w, "%s to %s at %.0f", name(from), name(to), cabin);
                CHECK(v.finish(), "%s: never settled", w);
                CHECK(v.f.mode() == to, "%s: fan is %s", w, name(v.f.mode()));
                agrees(v, w);
                TEST_ASSERT_EQUAL_STRING("", v.hub.view(v.now).note.c_str());
                CHECK(!v.f.pressedDuringLid, "%s: pressed while the lid was moving", w);
            }
}

/// Stopping the fan starts its lid closing. When it's wanted open it's turned round at once, not closed first.
void test_the_lid_isnt_closed_first() {
    struct {
        Mode from, to;
        int presses;
    } cases[] = {{Mode::manual, Mode::vent, 2}, {Mode::automatic, Mode::vent, 2}, {Mode::automatic, Mode::manual, 2}};
    for (auto c : cases)
        for (int running : {1, 4, 10}) {
            Van v = in(c.from);
            if (c.from == Mode::manual) v.ask(speed(running)), v.finish();
            const int presses = v.f.presses;
            const Millis asked = v.now;
            v.f.lidClosing = 0;
            v.ask(c.to);
            while (v.f.mode() != c.to || v.now < v.f.lidMovesUntil) {
                v.step();
                CHECK(v.now - asked < 6 * kSecond, "%s to %s at %d: the lid isn't open after 6 s", name(c.from),
                      name(c.to), running);
            }
            CHECK(v.f.lidClosing <= kSecond, "%s to %s at %d: closed for %d ms", name(c.from), name(c.to), running,
                  int(v.f.lidClosing));
            CHECK(v.finish(), "%s to %s: never settled", name(c.from), name(c.to));
            if (c.to == Mode::vent) TEST_ASSERT_EQUAL(c.presses, v.f.presses - presses);
            TEST_ASSERT_EQUAL_STRING("", v.hub.view(v.now).note.c_str());
            agrees(v, "turned round");
        }
}

/// Vent with the lid already closed (recirculating, or Auto waiting): nothing to wait for either.
void test_vent_from_a_closed_lid_opens_at_once() {
    for (bool automatic : {false, true}) {
        Van v = in(automatic ? Mode::automatic : Mode::manual, automatic ? 60 : 90);
        if (!automatic) v.ask(lid(false)), v.finish();
        TEST_ASSERT_FALSE(v.f.lidOpen);
        v.ask(Mode::vent), v.run(3 * kSecond);
        TEST_ASSERT_TRUE(v.f.lidOpen && !v.f.on && !v.f.autoOn);
        TEST_ASSERT_TRUE(v.finish());
        agrees(v, "from closed");
    }
}

/// Either of the two presses is missed, at every speed: made up, once.
void test_a_missed_press_while_turning_round() {
    struct {
        Mode from, to;
    } cases[] = {{Mode::manual, Mode::vent}, {Mode::automatic, Mode::vent}, {Mode::automatic, Mode::manual}};
    for (auto c : cases)
        for (int skip : {0, 1})
            for (int s = 1; s <= 10; s++)
                for (bool shut : {false, true}) {
                    if (shut && c.from != Mode::manual) continue;
                    Van v = in(c.from);
                    if (c.from == Mode::manual) v.ask(speed(s)), v.finish();
                    if (shut) v.ask(lid(false)), v.finish();
                    v.f.skip = skip, v.f.ignore = 1;
                    v.ask(c.to);
                    char w[90];
                    snprintf(w, sizeof w, "%s (%d%s) to %s, press %d missed", name(c.from), s, shut ? ", shut" : "",
                             name(c.to), skip + 1);
                    CHECK(v.finish(), "%s: never settled", w);
                    CHECK(v.f.mode() == c.to, "%s: fan is %s", w, name(v.f.mode()));
                    agrees(v, w);
                }
}

/// Ten degrees: each press goes out as soon as the board has done the last (it keeps the pause between them).
void test_presses_follow_at_once() {
    fan::Controller c(Van::start());
    Millis t = kMinute;
    uint32_t done = 0;
    auto heard = [&](bool light) { c.report({13.2, 0.02, light, 1, done, false, 0.02}, t); };
    heard(false);
    TEST_ASSERT_TRUE(c.request(temp(70), t) == Answer::nothing);
    fan::Request q;
    q.mode = Mode::automatic, q.setTemp = 68;
    c.request(q, t);
    int steps = 0;
    for (int i = 0; i < 40 && c.view(t).busy; i++) {
        const fan::Press p = c.next(t);
        if (p.button == Button::slower) steps++;
        else TEST_ASSERT_FALSE(steps && steps < 10);  // none late
        if (p.button != Button::none) done = p.number;
        t += 200, heard(done > 0);
    }
    TEST_ASSERT_EQUAL(10, steps);
}

void test_same_mode_does_nothing() {
    for (Mode m : kModes) {
        Van v = in(m);
        const int before = v.f.presses;
        TEST_ASSERT_TRUE(v.ask(m) == Answer::nothing);
        v.finish();
        TEST_ASSERT_EQUAL(before, v.f.presses);
    }
}

void test_shows_the_request_at_once() {
    Van v = in(Mode::off);
    v.ask(Mode::manual);
    const fan::View s = v.hub.view(v.now);
    TEST_ASSERT_TRUE(s.mode == Mode::manual && s.busy && s.lidOpen);
    TEST_ASSERT_EQUAL(5, s.speed);
}

void test_manual_starts_afresh() {
    // From air in, lid closed, speed 7 and a timer: back to Manual is air out, lid open, 7, no timer.
    for (Mode between : {Mode::off, Mode::vent, Mode::automatic}) {
        Van v = in(Mode::manual);
        v.ask(speed(7)), v.finish();
        v.ask(timer(45)), v.ask(air(false)), v.finish();
        v.ask(lid(false)), v.finish();
        v.ask(between), v.finish();
        TEST_ASSERT_EQUAL(0, v.hub.view(v.now).timerLeftS);
        v.ask(Mode::manual), v.finish();
        TEST_ASSERT_EQUAL(7, v.f.speed);
        TEST_ASSERT_TRUE(v.f.airOut && v.f.lidOpen);
        TEST_ASSERT_EQUAL(0, v.hub.view(v.now).timerLeftS);
        agrees(v, name(between));
    }
}

void test_auto_waits_when_cool() {
    Van v = in(Mode::automatic, 60);
    fan::View s = v.hub.view(v.now);
    TEST_ASSERT_TRUE(s.mode == Mode::automatic && !s.running && !s.lidOpen);
    v.f.cabinF = 85;  // it warms: the fan starts by itself
    v.run(20 * kSecond);
    agrees(v, "warmed");
    TEST_ASSERT_TRUE(v.hub.view(v.now).running);
}

// ---- Controls

void test_speed() {
    Van v = in(Mode::manual);
    for (int s : {1, 10, 4, 5, 1}) {
        v.ask(speed(s)), v.finish();
        TEST_ASSERT_EQUAL(s, v.f.speed);
        agrees(v, "speed");
    }
    for (Mode m : {Mode::off, Mode::vent}) {  // the slider starts Manual
        Van w = in(m);
        w.ask(speed(8)), w.finish();
        TEST_ASSERT_TRUE(w.f.mode() == Mode::manual);
        TEST_ASSERT_EQUAL(8, w.f.speed);
    }
    Van a = in(Mode::automatic);
    TEST_ASSERT_TRUE(a.ask(speed(9)) == Answer::nothing);  // locked in Auto
}

void test_only_the_difference_is_pressed() {
    Van v = in(Mode::automatic);
    v.ask(temp(70)), v.finish();
    const int before = v.f.presses;
    v.ask(temp(72)), v.finish();
    TEST_ASSERT_EQUAL(72, v.f.setTemp);
    TEST_ASSERT_EQUAL(2, v.f.presses - before);
    v.ask(Mode::off), v.finish();
    const int off = v.f.presses;
    v.ask(Mode::automatic), v.finish();  // the fan remembered 72: one press
    TEST_ASSERT_EQUAL(1, v.f.presses - off);
    TEST_ASSERT_EQUAL(72, v.f.setTemp);
}

void test_set_temp_first_time_counts_from_78() {
    fan::Saved s = Van::start();
    s.fanTemp.reset();
    s.wantedTemp = 74;
    Van v(s);
    v.f.setTemp = 91;  // whatever it was left on
    v.run(3 * kSecond);
    v.ask(Mode::automatic);
    TEST_ASSERT_TRUE(v.finish());
    TEST_ASSERT_EQUAL(74, v.f.setTemp);
    agrees(v, "first time");
}

void test_air_and_lid() {
    for (Mode m : {Mode::automatic, Mode::manual}) {
        Van v = in(m);
        v.ask(air(false)), v.finish();
        TEST_ASSERT_FALSE(v.f.airOut);
        agrees(v, "air in");
        v.ask(air(true)), v.finish();
        TEST_ASSERT_TRUE(v.f.airOut);
    }
    Van v = in(Mode::manual);
    v.ask(lid(false)), v.finish();
    TEST_ASSERT_TRUE(v.f.on && !v.f.lidOpen);
    agrees(v, "lid closed");
    TEST_ASSERT_TRUE(v.hub.view(v.now).mode == Mode::manual);
    TEST_ASSERT_TRUE(v.ask(air(false)) == Answer::nothing);  // no effect until it opens
    v.ask(lid(true)), v.finish();
    TEST_ASSERT_TRUE(v.f.lidOpen);
    for (Mode m : {Mode::off, Mode::vent, Mode::automatic}) {  // dimmed there
        Van w = in(m);
        TEST_ASSERT_TRUE(w.ask(lid(false)) == Answer::nothing);
        TEST_ASSERT_TRUE(w.ask(lid(true)) == Answer::nothing);
    }
}

// ---- The latest request wins

void test_new_request_at_every_step() {
    for (Mode from : kModes)
        for (Mode to : kModes)
            for (Mode then : kModes) {
                if (to == from) continue;
                const Van settled = in(from);
                for (Millis at = 0; at < 25 * kSecond; at += 700) {
                    Van v = settled;
                    v.ask(to), v.run(at), v.ask(then);
                    char w[80];
                    snprintf(w, sizeof w, "%s to %s, %s after %d ms", name(from), name(to), name(then), int(at));
                    CHECK(v.finish(), "%s: never settled", w);
                    CHECK(v.f.mode() == then, "%s: fan is %s", w, name(v.f.mode()));
                    agrees(v, w);
                    CHECK(!v.f.pressedDuringLid, "%s: pressed while the lid was moving", w);
                }
            }
}

void test_slider_moved_again_before_done() {
    for (Millis at = 0; at < 6 * kSecond; at += 100) {
        Van v = in(Mode::manual);
        v.ask(speed(10)), v.run(at), v.ask(speed(2));
        TEST_ASSERT_TRUE(v.finish());
        TEST_ASSERT_EQUAL(2, v.f.speed);
        agrees(v, "slider");
    }
}

// ---- One step in advance

/// Ten steps one after the other, the next always at the board before it's needed.
void test_steps_dont_wait_for_messages() {
    for (bool queues : {true, false}) {
        Van v = in(Mode::automatic);
        v.b.queues = queues;
        const int before = v.f.presses;
        const Millis from = v.now;
        v.ask(temp(68));
        while (v.f.setTemp != 68 && v.now < from + kMinute) v.step();
        if (queues) TEST_ASSERT_LESS_OR_EQUAL(10 * 200 + 200, v.now - from);
        TEST_ASSERT_TRUE(v.finish());
        TEST_ASSERT_EQUAL(10, v.f.presses - before);
        agrees(v, queues ? "in advance" : "older board");
        if (!queues) TEST_ASSERT_EQUAL(1, v.refused);  // asked once: that one doesn't
        v.refused = 0, v.ask(temp(75)), v.finish();
        TEST_ASSERT_EQUAL(0, v.refused);
        agrees(v, "back");
    }
}

/// Tap by tap, changing direction at any moment: every tap counts, and it ends on the last one.
void test_every_tap_as_it_comes() {
    for (Mode m : {Mode::automatic, Mode::manual})
        for (Millis every : {100, 200, 300, 500})
            for (int turn = 1; turn < 8; turn++) {
                Van v = in(m);
                int want = m == Mode::automatic ? 78 : 5;
                if (m == Mode::manual) v.ask(speed(5)), v.finish();
                for (int i = 0; i < 8; i++) {
                    want += (i < turn ? 1 : -1);
                    if (m == Mode::manual) want = std::clamp(want, 1, 10);
                    v.ask(m == Mode::automatic ? temp(want) : speed(want)), v.run(every);
                }
                TEST_ASSERT_TRUE(v.finish());
                TEST_ASSERT_EQUAL(want, m == Mode::automatic ? v.f.setTemp : v.f.speed);
                agrees(v, "tap by tap");
            }
}

/// Another mode asked for while two steps are at the board.
void test_a_mode_right_after_steps() {
    for (Mode m : {Mode::automatic, Mode::manual})
        for (Mode to : kModes)
            for (Millis at = 100; at < 2 * kSecond; at += 100) {
                if (m == to) continue;
                Van v = in(m);
                v.ask(m == Mode::automatic ? temp(70) : speed(1)), v.run(at), v.ask(to);
                TEST_ASSERT_TRUE(v.finish());
                CHECK(v.f.mode() == to, "%s %d ms into steps: fan is %s", name(to), int(at), name(v.f.mode()));
                agrees(v, "mode after steps");
            }
}

/// Things go wrong with two at the board: what's counted is what was pressed.
void test_faults_with_a_step_in_advance() {
    const std::pair<const char*, void (*)(Van&)> faults[] = {
        {"dropout", [](Van& v) { v.link = false, v.run(4 * kSecond), v.link = true; }},
        {"long dropout", [](Van& v) { v.link = false, v.run(30 * kSecond), v.link = true; }},
        {"unheard", [](Van& v) { v.deaf = true, v.run(4 * kSecond), v.deaf = false; }},
        {"hub restart", [](Van& v) { v.hubRestart(); }},
        {"board restart", [](Van& v) { v.boardRestart(); }},
        {"power cut", [](Van& v) { v.powerCut(); }},
    };
    for (Mode m : {Mode::automatic, Mode::manual})
        for (const auto& [what, fault] : faults)
            for (Millis at = 100; at < 3 * kSecond; at += 100) {
                Van v = in(m);
                v.ask(m == Mode::automatic ? temp(68) : speed(10)), v.run(at);
                fault(v);
                char w[80];
                snprintf(w, sizeof w, "%s %d ms into steps in %s", what, int(at), name(m));
                CHECK(v.finish(), "%s: never settled", w);
                agrees(v, w);
                v.ask(m), v.finish();
                v.ask(m == Mode::automatic ? temp(74) : speed(4));
                CHECK(v.finish(), "%s: then never settled", w);
                CHECK((m == Mode::automatic ? v.f.setTemp : v.f.speed) == (m == Mode::automatic ? 74 : 4),
                      "%s: then wrong", w);
                agrees(v, w);
            }
}

/// No answer to a press (it may not have got there): nothing's sent on top of it, or a miss would count as done.
void test_nothing_in_advance_of_an_unanswered_press() {
    fan::Controller c(Van::start());
    Millis now = kMinute;
    c.report({13.2, 0.02, true, 1, 0, false, 0.0}, now);
    for (int i = 0; i < 100; i++) c.report({13.2, 0.02, true, 1, 0, false, 0.0}, now += 100), c.next(now);
    TEST_ASSERT_TRUE(c.view(now).mode == Mode::automatic);
    c.request(temp(70), now);
    const fan::Press p = c.next(now);
    TEST_ASSERT_TRUE(p.button == Button::slower);
    TEST_ASSERT_TRUE(c.next(now + 50).button == Button::none);
    c.taken(p.number);
    TEST_ASSERT_TRUE(c.next(now + 100).button == Button::slower);
    TEST_ASSERT_TRUE(c.next(now + 150).button == Button::none);  // one at most
}

// ---- Presses the fan ignores

void test_measured_press_is_tried_once_more() {
    struct {
        Mode from, to;
    } cases[] = {{Mode::off, Mode::manual},
                 {Mode::manual, Mode::off},
                 {Mode::off, Mode::automatic},
                 {Mode::automatic, Mode::off}};
    for (auto c : cases) {
        Van v = in(c.from);
        v.f.ignore = 1;
        v.ask(c.to);
        CHECK(v.finish() && v.f.mode() == c.to, "%s to %s: not retried", name(c.from), name(c.to));
        agrees(v, "retried");
        Van w = in(c.from);
        w.f.ignore = 99;
        const int before = w.f.presses;
        w.ask(c.to);
        TEST_ASSERT_TRUE(w.finish());
        TEST_ASSERT_EQUAL(2, w.f.presses - before);  // once more, then it says so
        TEST_ASSERT_EQUAL_STRING("no change", w.hub.view(w.now).note.c_str());
        w.f.ignore = 0;
        agrees(w, "gave up");
        w.ask(c.to), w.finish();  // and the note goes with the next request
        TEST_ASSERT_EQUAL_STRING("", w.hub.view(w.now).note.c_str());
    }
}

void test_missed_speed_press_is_made_up() {
    Van v = in(Mode::manual);
    v.f.ignore = 1;
    v.ask(speed(9));
    TEST_ASSERT_TRUE(v.finish());
    TEST_ASSERT_EQUAL(9, v.f.speed);
    agrees(v, "made up");
    v.f.ignore = 99;
    v.ask(speed(3));
    TEST_ASSERT_TRUE(v.finish());
    TEST_ASSERT_EQUAL_STRING("no change", v.hub.view(v.now).note.c_str());
    agrees(v, "stuck speed");
}

void test_unmeasured_press_is_never_repeated() {
    Van v = in(Mode::off);
    v.b.peaks = false;  // an older board: the lid can't be seen to arrive
    v.f.ignore = 99;
    const int before = v.f.presses;
    v.ask(Mode::vent), v.finish();
    TEST_ASSERT_EQUAL(1, v.f.presses - before);
    Van w = in(Mode::manual);
    w.f.ignore = 99;
    const int air0 = w.f.presses;
    w.ask(air(false)), w.finish();
    TEST_ASSERT_EQUAL(1, w.f.presses - air0);
}

// ---- The lid, seen by its motor (the real fan, 2026-12-23)

/// Opened from Off on the real fan, once a second: the hub took the motor for the fan (Manual, then Off).
void test_lid_motor_is_not_the_fan() {
    fan::Controller c(Van::start());
    Millis t = kMinute;
    auto heard = [&](double volts, double mV, uint32_t press) {
        c.report({volts, mV / 10, false, 1, press, false, mV / 10}, t);
    };
    heard(13.34, 0.46, 0);
    fan::Request q;
    q.mode = Mode::vent;
    TEST_ASSERT_TRUE(c.request(q, t) == Answer::accepted);
    const uint32_t n = c.next(t).number;
    const double real[][2] = {{13.38, -0.34}, {13.25, 1.11},  {13.20, 2.05}, {13.57, 1.57},  {13.46, 3.23},
                              {13.19, 14.71}, {13.53, -1.14}, {13.43, 0.49}, {13.42, -0.65}, {13.64, 0.74},
                              {13.45, 0.66},  {13.36, 0.79},  {13.68, 0.54}, {13.40, 0.40},  {13.40, 0.30},
                              {13.40, 0.30},  {13.40, 0.30},  {13.40, 0.30}};
    for (const auto& r : real) {
        t += kSecond;
        heard(r[0], r[1], n);
        for (int i = 0; i < 9; i++) TEST_ASSERT_TRUE(c.next(t + i * 100).button == Button::none);
        CHECK(c.view(t).mode == Mode::vent && c.view(t).lidOpen, "%d s in: shows %s", int((t - kMinute) / kSecond),
              name(c.view(t).mode));
    }
    TEST_ASSERT_FALSE(c.view(t).busy);
}

/// Nothing but what was asked is ever shown on the way.
void test_nothing_else_shows_on_the_way() {
    for (double cabin : {90.0, 60.0})
        for (Mode from : kModes)
            for (Mode to : kModes) {
                if (from == to) continue;
                Van v = in(from, cabin);
                v.ask(to);
                for (int i = 0; i < 500; i++) {
                    v.step();
                    CHECK(v.hub.view(v.now).mode == to, "%s to %s, %d ms in: shows %s", name(from), name(to), i * 100,
                          name(v.hub.view(v.now).mode));
                }
            }
}

void test_lid_press_is_seen_to_work() {
    for (Mode to : {Mode::vent, Mode::off}) {
        const Mode from = to == Mode::off ? Mode::vent : Mode::off;
        Van v = in(from);
        v.f.ignore = 1;
        const int before = v.f.presses;
        v.ask(to);
        CHECK(v.finish() && v.f.mode() == to, "%s: a missed lid press wasn't made up", name(to));
        TEST_ASSERT_EQUAL(2, v.f.presses - before);
        agrees(v, "lid made up");
        Van w = in(from);
        w.f.ignore = 99;
        w.ask(to), w.finish();
        TEST_ASSERT_EQUAL_STRING("no change", w.hub.view(w.now).note.c_str());
        agrees(w, "lid gave up");
    }
}

/// Not heard for part of the move: it may well have worked, so it isn't pressed again.
void test_a_lid_move_not_heard_is_not_repeated() {
    for (Millis at = 0; at < 9 * kSecond; at += 300)
        for (bool restart : {false, true}) {
            Van v = in(Mode::off);
            v.ask(Mode::vent), v.run(400);
            const int before = v.f.presses;
            v.run(at);
            if (restart) v.boardRestart();
            else v.deaf = true, v.run(4 * kSecond), v.deaf = false, v.b.peak = 0;
            v.finish();
            CHECK(v.f.presses == before && v.f.lidOpen, "quiet %d ms in: pressed again", int(at));
            agrees(v, "lid unheard");
        }
}

void test_lid_by_hand_shows() {
    Van v = in(Mode::off);
    for (int i = 0; i < 4; i++) {
        v.f.press(Button::lid, v.now);
        for (int s = 0; s < 200; s++) {
            v.step();
            const Mode m = v.hub.view(v.now).mode;
            TEST_ASSERT_TRUE(m == Mode::off || m == Mode::vent);
        }
        agrees(v, "lid by hand");
    }
}

/// Reversing stops it for 5 s and starts it with a surge: neither means anything.
void test_reversing_takes_one_press() {
    for (int s : {1, 4, 10}) {
        Van v = in(Mode::manual);
        v.ask(speed(s)), v.finish();
        for (bool out : {false, true}) {
            const int before = v.f.presses;
            v.ask(air(out)), v.finish();
            TEST_ASSERT_EQUAL(1, v.f.presses - before);
            agrees(v, "reversed");
        }
    }
}

/// Slowing down it coasts, drawing less than it will: from 4 to 3 the hub went back to 4.
void test_slowing_down_takes_only_its_presses() {
    Van v = in(Mode::manual);
    int at = 5;
    for (int s : {4, 3, 7, 3, 10, 1, 2, 1}) {
        const int before = v.f.presses;
        v.ask(speed(s)), v.finish();
        CHECK(v.f.speed == s && v.f.presses - before == std::abs(s - at), "%d to %d: at %d after %d presses", at, s,
              v.f.speed, v.f.presses - before);
        TEST_ASSERT_EQUAL_STRING("", v.hub.view(v.now).note.c_str());
        at = s;
    }
}

/// Calibrating leaves the fan at the speed the hub starts Manual with.
void test_manual_after_calibrating() {
    for (Mode m : kModes) {
        Van v = in(m);
        v.hub.calibrate(v.now), v.finish(3 * kMinute);
        v.ask(Mode::off), v.finish();
        const int before = v.f.presses, from = v.f.speed;
        v.ask(speed(3)), v.finish();
        TEST_ASSERT_EQUAL(3, v.f.speed);
        TEST_ASSERT_EQUAL(1 + std::abs(from - 3), v.f.presses - before);  // on, then only the difference
        agrees(v, "after calibrating");
    }
}

/// A speed chosen with the fan off: it starts at the one it last ran at, and is stepped from there at once.
void test_speed_from_off_is_counted_from_the_last() {
    Van v = in(Mode::manual);
    v.ask(speed(7)), v.finish(), v.ask(Mode::off), v.finish();
    const int before = v.f.presses;
    v.ask(speed(3)), v.run(5 * kSecond);
    TEST_ASSERT_EQUAL(3, v.f.speed);
    v.finish();
    TEST_ASSERT_EQUAL(1 + 4, v.f.presses - before);
    agrees(v, "from off");
}

// ---- Connection, restarts, power

void test_not_responding() {
    Van v = in(Mode::manual);
    v.link = false;
    v.run(20 * kSecond);
    const int before = v.f.presses;
    TEST_ASSERT_FALSE(v.hub.view(v.now).reachable);
    TEST_ASSERT_TRUE(v.ask(Mode::off) == Answer::notResponding);
    TEST_ASSERT_EQUAL_STRING("fan not responding", v.hub.view(v.now).note.c_str());
    TEST_ASSERT_TRUE(v.hub.view(v.now).mode == Mode::manual);  // the last state
    v.link = true;
    v.run(kMinute);
    TEST_ASSERT_EQUAL(before, v.f.presses);  // nothing moves later by surprise
}

void test_silence_is_not_a_failed_press() {
    // Starting takes a moment to show. The board isn't heard just before it does, for almost as long as the
    // hub waits: judged on that silence it would press again, and turn the fan off.
    for (Millis at = 800; at < 3 * kSecond; at += 100) {
        Van v = in(Mode::off);
        const int before = v.f.presses;
        v.ask(Mode::manual), v.run(at);
        v.deaf = true, v.run(9400), v.deaf = false;
        TEST_ASSERT_TRUE(v.finish());
        TEST_ASSERT_EQUAL(1, v.f.presses - before);
        agrees(v, "quiet while starting");
    }
}

/// Something goes wrong at every step of every change; whatever then shows is what the fan is doing, and
/// the next request still works.
template <typename Fault>
void faultAtEveryStep(const char* what, Fault fault) {
    for (Mode from : kModes)
        for (Mode to : kModes) {
            if (from == to) continue;
            const Van settled = in(from);
            for (Millis at = 0; at < 25 * kSecond; at += 300) {
                Van v = settled;
                v.ask(to), v.run(at);
                // Unknowable: Auto pressed from closed, and the power gone before the motor turned.
                if (what[0] == 'p' && from == Mode::off && to == Mode::automatic && at > 0 &&
                    !v.hub.view(v.now).running)
                    continue;
                fault(v);
                char w[80];
                snprintf(w, sizeof w, "%s %d ms into %s to %s", what, int(at), name(from), name(to));
                CHECK(v.finish(), "%s: never settled", w);
                agrees(v, w);
                for (Mode m : {Mode::vent, Mode::manual, Mode::off}) {
                    v.ask(m);
                    CHECK(v.finish() && v.f.mode() == m, "%s: then %s, fan is %s", w, name(m), name(v.f.mode()));
                }
                agrees(v, w);
            }
        }
}
void test_short_dropout_at_every_step() {
    faultAtEveryStep("dropout", [](Van& v) { v.link = false, v.run(4 * kSecond), v.link = true; });
}
void test_long_dropout_at_every_step() {
    faultAtEveryStep("long dropout", [](Van& v) {
        v.link = false, v.run(30 * kSecond);
        TEST_ASSERT_FALSE(v.hub.view(v.now).busy);  // given up
        const int before = v.f.presses;
        v.link = true, v.run(15 * kSecond);
        TEST_ASSERT_EQUAL(before, v.f.presses);
    });
}
void test_board_restart_at_every_step() {
    faultAtEveryStep("board restart", [](Van& v) { v.boardRestart(); });
}
void test_hub_restart_at_every_step() {
    faultAtEveryStep("hub restart", [](Van& v) {
        v.hubRestart();
        const int before = v.f.presses;
        v.run(20 * kSecond);
        TEST_ASSERT_EQUAL(before, v.f.presses);  // it presses nothing
    });
}
void test_power_cut_at_every_step() {
    faultAtEveryStep("power cut", [](Van& v) {
        v.powerCut();
        const int before = v.f.presses;
        v.run(20 * kSecond);
        TEST_ASSERT_EQUAL(before, v.f.presses);  // it stays off
        TEST_ASSERT_FALSE(v.hub.view(v.now).running);
        TEST_ASSERT_TRUE(v.hub.view(v.now).mode == (v.f.lidOpen ? Mode::vent : Mode::off));
    });
}

void test_set_temp_comes_back_after_a_power_cut() {
    Van v = in(Mode::automatic);
    v.ask(temp(70)), v.finish();
    v.powerCut(), v.run(20 * kSecond);
    TEST_ASSERT_EQUAL(78, v.f.setTemp);
    v.ask(Mode::automatic), v.finish();
    TEST_ASSERT_EQUAL(70, v.f.setTemp);
    agrees(v, "after the cut");
}

// ---- Timer

void test_timer_steps() {
    // Every 5 minutes, from the time left; held, every 15.
    const struct {
        int left;
        bool up;
        int by, to;
    } all[] = {
        {37, true, 5, 40},   {37, false, 5, 35},  {0, true, 5, 5},      {40, true, 5, 45},
        {40, false, 5, 35},  {5, false, 5, 0},    {3, false, 5, 0},     {0, false, 5, 0},
        {239, true, 5, 240}, {240, true, 5, 240}, {240, false, 5, 235}, {40, true, 15, 45},
        {40, false, 15, 30}, {45, true, 15, 60},  {10, false, 15, 0},   {235, true, 15, 240},
    };
    for (const auto& c : all) {
        const int got = fan::timerStep(c.left * 60, c.up, c.by);
        CHECK(got == c.to, "%d %s by %d: %d, not %d", c.left, c.up ? "up" : "down", c.by, got, c.to);
    }
    TEST_ASSERT_EQUAL(40, fan::timerStep(36 * 60 + 1, true));  // 36:01 left shows as 37
}

void test_timer_turns_it_off() {
    Van v = in(Mode::manual);
    v.ask(timer(15));
    TEST_ASSERT_EQUAL(15 * 60, v.hub.view(v.now).timerLeftS);
    v.run(5 * kMinute);
    v.ask(speed(8)), v.ask(air(false)), v.ask(lid(false));  // none of these touch it
    TEST_ASSERT_INT_WITHIN(2, 10 * 60, v.hub.view(v.now).timerLeftS);
    v.run(9 * kMinute);
    TEST_ASSERT_TRUE(v.f.on);
    v.run(90 * kSecond);
    TEST_ASSERT_TRUE(v.f.mode() == Mode::off);
    agrees(v, "timer done");
}

void test_timer_is_manual_only() {
    for (Mode m : {Mode::off, Mode::vent, Mode::automatic}) {
        Van v = in(m);
        TEST_ASSERT_TRUE(v.ask(timer(30)) == Answer::nothing);
        TEST_ASSERT_EQUAL(0, v.hub.view(v.now).timerLeftS);
    }
    Van v = in(Mode::manual);
    v.ask(timer(30)), v.ask(timer(0));
    TEST_ASSERT_EQUAL(0, v.hub.view(v.now).timerLeftS);
}

void test_timer_keeps_trying() {
    Van v = in(Mode::manual);
    v.ask(timer(15));
    v.run(14 * kMinute);
    v.link = false, v.run(5 * kMinute);
    TEST_ASSERT_TRUE(v.f.on && v.hub.view(v.now).mode == Mode::manual);  // still shown running: it is
    v.link = true, v.run(kMinute);
    TEST_ASSERT_TRUE(v.f.mode() == Mode::off);
    Van w = in(Mode::manual);  // or the fan ignores it for a while
    w.ask(timer(15)), w.run(14 * kMinute);
    w.f.ignore = 6, w.run(15 * kMinute);
    TEST_ASSERT_TRUE(w.f.mode() == Mode::off);
}

void test_timer_through_a_hub_restart() {
    Van v = in(Mode::manual);
    v.ask(timer(30)), v.run(10 * kMinute);
    v.hubRestart(60), v.run(5 * kSecond);
    TEST_ASSERT_INT_WITHIN(5, 19 * 60, v.hub.view(v.now).timerLeftS);
    Van w = in(Mode::manual);
    w.ask(timer(15)), w.run(14 * kMinute);
    w.hubRestart(180), w.run(40 * kSecond);  // it ran out meanwhile
    TEST_ASSERT_TRUE(w.f.mode() == Mode::off);
}

// ---- The keypad

void test_keypad_changes_that_show() {
    Van v = in(Mode::manual);
    v.ask(timer(30)), v.run(5 * kSecond);
    v.f.press(Button::power, v.now), v.run(20 * kSecond);
    agrees(v, "stopped by hand");
    TEST_ASSERT_EQUAL(0, v.hub.view(v.now).timerLeftS);
    v.f.press(Button::power, v.now), v.run(20 * kSecond);
    agrees(v, "started by hand");
    v.f.press(Button::faster, v.now), v.f.press(Button::faster, v.now), v.run(20 * kSecond);
    agrees(v, "faster by hand");
    v.f.press(Button::automatic, v.now), v.run(20 * kSecond);
    agrees(v, "auto by hand");
    v.f.press(Button::power, v.now), v.run(20 * kSecond);
    agrees(v, "auto off by hand");
}

void test_reversing_by_hand_is_not_a_stop() {
    Van v = in(Mode::manual);
    v.ask(timer(30));
    v.f.press(Button::direction, v.now);  // 5 s without power
    for (int i = 0; i < 100; i++) {
        v.step();
        TEST_ASSERT_TRUE(v.hub.view(v.now).mode == Mode::manual);
    }
    TEST_ASSERT_GREATER_THAN(0, v.hub.view(v.now).timerLeftS);
}

// ---- Resync

void test_resync_puts_everything_right() {
    for (Mode m : kModes)
        for (Button moved : {Button::lid, Button::direction, Button::faster}) {
            Van v = in(m);
            if (m == Mode::automatic) v.ask(temp(71)), v.finish();
            if (m == Mode::manual) v.ask(speed(7)), v.ask(timer(60)), v.finish();
            v.f.press(moved, v.now), v.run(15 * kSecond);  // by hand, mostly unseen
            const int shownSpeed = v.hub.view(v.now).speed;
            const Mode m1 = v.hub.view(v.now).mode;  // the lid moved from Off is seen: that's Vent now
            TEST_ASSERT_TRUE(v.ask(resync()) == Answer::accepted);
            TEST_ASSERT_TRUE(v.hub.view(v.now).resyncing);
            CHECK(v.finish(), "resync in %s never settled", name(m));
            CHECK(v.f.mode() == m1, "resync in %s: fan is %s", name(m), name(v.f.mode()));
            agrees(v, "resynced");
            TEST_ASSERT_FALSE(v.hub.view(v.now).resyncing);
            if (m == Mode::automatic) TEST_ASSERT_EQUAL(71, v.f.setTemp);
            if (m == Mode::manual) {
                TEST_ASSERT_EQUAL(shownSpeed, v.f.speed);
                TEST_ASSERT_INT_WITHIN(120, 60 * 60, v.hub.view(v.now).timerLeftS);
            }
        }
}

void test_a_tap_cancels_resync() {
    for (Millis at = 0; at < 30 * kSecond; at += 900) {
        Van v = in(Mode::manual);
        v.ask(resync()), v.run(at), v.ask(Mode::vent);
        TEST_ASSERT_FALSE(v.hub.view(v.now).resyncing);
        TEST_ASSERT_TRUE(v.finish());
        TEST_ASSERT_TRUE(v.f.mode() == Mode::vent);
        agrees(v, "cancelled");
    }
}

// ---- Speed from power

void test_speed_from_power() {
    const fan::Calibration c = calibrated();
    Fan f;
    f.on = true;
    for (double volts : {12.0, 12.8, 13.2, 14.4})
        for (int s = 1; s <= 10; s++) {
            f.volts = volts, f.speed = s;
            for (double noise : {0.98, 1.0, 1.02}) {
                const double a = f.amps(kMinute) * noise;
                TEST_ASSERT_TRUE(c.running(volts, a));
                TEST_ASSERT_EQUAL(s, c.speed(volts, a).value_or(-1));
            }
        }
    f.on = false;
    TEST_ASSERT_FALSE(c.running(13.2, f.amps(kMinute)));
    // Speeds that draw nearly the same: it says nothing rather than guess.
    fan::Calibration close = c;
    close.amps[2] = close.amps[1] * 1.03;
    TEST_ASSERT_TRUE(close.running(c.volts, close.amps[1]));
    TEST_ASSERT_FALSE(close.speed(c.volts, close.amps[1]).has_value());
    TEST_ASSERT_FALSE(fan::Calibration().speed(13.2, 1).has_value());
    TEST_ASSERT_TRUE(fan::Calibration().running(13.2, 1));
}

void test_works_when_speeds_cant_be_told_apart() {
    fan::Saved s = Van::start();
    for (int i = 1; i <= 10; i++) s.calibration.amps[i] = s.calibration.amps[1] * (1 + i * 0.001);
    Van v(s);
    v.run(3 * kSecond);
    v.ask(Mode::manual), v.finish();
    for (int n : {9, 2, 6}) {  // counted instead
        v.ask(speed(n)), v.finish();
        TEST_ASSERT_EQUAL(n, v.f.speed);
        TEST_ASSERT_EQUAL(n, v.hub.view(v.now).speed);
    }
}

void test_calibration() {
    for (Mode m : kModes) {
        fan::Saved s;
        s.fanTemp = 78;
        Van v(s);
        v.run(3 * kSecond);
        v.ask(m), v.finish();
        TEST_ASSERT_TRUE(v.hub.calibrate(v.now) == Answer::accepted);
        TEST_ASSERT_TRUE(v.hub.view(v.now).calibrating);
        CHECK(v.finish(3 * kMinute), "calibrating from %s never finished", name(m));
        const fan::Calibration c = v.hub.saved(v.now).calibration, right = calibrated();
        for (int i = 1; i <= 10; i++) TEST_ASSERT_DOUBLE_WITHIN(0.01, right.amps[i], c.amps[i]);
        CHECK(v.f.mode() == m, "after calibrating, %s became %s", name(m), name(v.f.mode()));  // back as it was
        agrees(v, "calibrated");
    }
}

// ---- Presses themselves

void test_one_press_at_a_time_numbered() {
    Van v = in(Mode::manual);
    v.ask(speed(10));
    const fan::Press a = v.hub.next(v.now);
    TEST_ASSERT_TRUE(a.button == Button::faster);
    for (int i = 0; i < 20; i++) TEST_ASSERT_TRUE(v.hub.next(v.now + i * 100).button == Button::none);
    v.hub.notSent(a.number, v.now + 2000);
    v.now += 3 * kSecond;
    v.hub.report({13.2, v.f.amps(v.now), false, v.b.boot, v.b.lastPress, false, std::nullopt}, v.now);
    const fan::Press b = v.hub.next(v.now);
    TEST_ASSERT_TRUE(b.button == Button::faster && b.number > a.number);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_every_mode_to_every_other);
    RUN_TEST(test_the_lid_isnt_closed_first);
    RUN_TEST(test_vent_from_a_closed_lid_opens_at_once);
    RUN_TEST(test_a_missed_press_while_turning_round);
    RUN_TEST(test_presses_follow_at_once);
    RUN_TEST(test_same_mode_does_nothing);
    RUN_TEST(test_shows_the_request_at_once);
    RUN_TEST(test_manual_starts_afresh);
    RUN_TEST(test_auto_waits_when_cool);
    RUN_TEST(test_speed);
    RUN_TEST(test_only_the_difference_is_pressed);
    RUN_TEST(test_set_temp_first_time_counts_from_78);
    RUN_TEST(test_air_and_lid);
    RUN_TEST(test_new_request_at_every_step);
    RUN_TEST(test_slider_moved_again_before_done);
    RUN_TEST(test_steps_dont_wait_for_messages);
    RUN_TEST(test_every_tap_as_it_comes);
    RUN_TEST(test_a_mode_right_after_steps);
    RUN_TEST(test_faults_with_a_step_in_advance);
    RUN_TEST(test_nothing_in_advance_of_an_unanswered_press);
    RUN_TEST(test_measured_press_is_tried_once_more);
    RUN_TEST(test_missed_speed_press_is_made_up);
    RUN_TEST(test_unmeasured_press_is_never_repeated);
    RUN_TEST(test_lid_motor_is_not_the_fan);
    RUN_TEST(test_nothing_else_shows_on_the_way);
    RUN_TEST(test_lid_press_is_seen_to_work);
    RUN_TEST(test_a_lid_move_not_heard_is_not_repeated);
    RUN_TEST(test_lid_by_hand_shows);
    RUN_TEST(test_reversing_takes_one_press);
    RUN_TEST(test_slowing_down_takes_only_its_presses);
    RUN_TEST(test_manual_after_calibrating);
    RUN_TEST(test_speed_from_off_is_counted_from_the_last);
    RUN_TEST(test_not_responding);
    RUN_TEST(test_silence_is_not_a_failed_press);
    RUN_TEST(test_short_dropout_at_every_step);
    RUN_TEST(test_long_dropout_at_every_step);
    RUN_TEST(test_board_restart_at_every_step);
    RUN_TEST(test_hub_restart_at_every_step);
    RUN_TEST(test_power_cut_at_every_step);
    RUN_TEST(test_set_temp_comes_back_after_a_power_cut);
    RUN_TEST(test_timer_steps);
    RUN_TEST(test_timer_turns_it_off);
    RUN_TEST(test_timer_is_manual_only);
    RUN_TEST(test_timer_keeps_trying);
    RUN_TEST(test_timer_through_a_hub_restart);
    RUN_TEST(test_keypad_changes_that_show);
    RUN_TEST(test_reversing_by_hand_is_not_a_stop);
    RUN_TEST(test_resync_puts_everything_right);
    RUN_TEST(test_a_tap_cancels_resync);
    RUN_TEST(test_speed_from_power);
    RUN_TEST(test_works_when_speeds_cant_be_told_apart);
    RUN_TEST(test_calibration);
    RUN_TEST(test_one_press_at_a_time_numbered);
    return UNITY_END();
}
