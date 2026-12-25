// The hub's fan page and dashboard tile: the approved wording in every mode, what's dimmed, and what the slider
// and buttons do before the hub is asked.
#include <unity.h>

#include "dashboard.h"
#include "fan_page.h"

using namespace hub;
using fan::Mode;
using fan::View;

void setUp() {}
void tearDown() {}

constexpr Millis T = kHour;
#define SAYS(want, got) TEST_ASSERT_EQUAL_STRING(want, (got).c_str())

View a(Mode m, int speed = 0, bool lid = true) {
    View v;
    v.known = v.reachable = true;
    v.mode = m, v.speed = speed, v.running = speed > 0, v.lidOpen = lid, v.setTemp = 72;
    return v;
}
FanPage page(const View& v) { return makeFanPage(v, T, T); }

void test_manual() {
    View v = a(Mode::manual, 6);
    v.timerLeftS = 45 * 60, v.watts = 23.2;
    const FanPage p = page(v);
    TEST_ASSERT_TRUE(p.known && !p.stale && p.mode == Mode::manual);
    SAYS("Running", p.state.word);
    SAYS("Manual, 45m left", p.state.line);
    SAYS("23 W", p.watts);
    SAYS("45m", p.timer);
    TEST_ASSERT_EQUAL(6, p.speed);
    TEST_ASSERT_TRUE(p.canSpeed && p.canAir && p.canLid && p.canTimer && !p.canSet);
}

void test_manual_lid_closed() {
    const FanPage p = page(a(Mode::manual, 6, false));
    TEST_ASSERT_TRUE(!p.canAir && p.canLid);
    SAYS("Manual", p.state.line);
    SAYS("Off", p.timer);
}

void test_auto() {
    View v = a(Mode::automatic, 3);
    v.airOut = false;
    const FanPage p = page(v);
    SAYS("Auto 72°", p.state.line);
    SAYS("72°", p.set);
    TEST_ASSERT_EQUAL(3, p.speed);  // it still reads, but it's locked
    TEST_ASSERT_TRUE(!p.canSpeed && p.canAir && !p.canLid && p.canSet && !p.canTimer);
}

void test_auto_waiting() {
    const FanPage p = page(a(Mode::automatic, 0, false));
    SAYS("Waiting", p.state.word);
    SAYS("Auto 72°", p.state.line);
    TEST_ASSERT_TRUE(!p.canAir && p.canSet);
}

void test_vent_and_off() {
    const FanPage vent = page(a(Mode::vent)), off = page(a(Mode::off, 0, false));
    SAYS("Vent", vent.state.word);
    SAYS("Lid open, fan off", vent.state.note);
    SAYS("Off", off.state.word);
    SAYS("Lid closed", off.state.note);
    SAYS("0 W", off.watts);
    for (const FanPage& p : {vent, off})  // moving the slider starts Manual; the rest is dimmed
        TEST_ASSERT_TRUE(p.canSpeed && !p.canAir && !p.canLid && !p.canSet && !p.canTimer && p.speed == 0);
}

void test_never_heard_and_stale() {
    const FanPage none = makeFanPage(std::nullopt, 0, T);
    TEST_ASSERT_FALSE(none.known);
    SAYS("–", none.state.word);
    TEST_ASSERT_TRUE(!none.canSpeed && !none.canAir && !none.canLid && !none.canSet && !none.canTimer);
    const FanPage old = makeFanPage(a(Mode::manual, 6), T, T + 5 * kMinute);
    TEST_ASSERT_TRUE(old.known && old.stale);
    SAYS("5m", old.age);
    SAYS("Running", old.state.word);
}

void test_why_it_didnt_happen() {
    View v = a(Mode::vent);
    v.note = "no change";
    SAYS("No change", page(v).state.note);
    TEST_ASSERT_TRUE(page(v).state.fault);
}

void test_timer_words() {
    SAYS("Off", timerText(0));
    SAYS("1m", timerText(1));
    SAYS("15m", timerText(900));
    SAYS("38m", timerText(37 * 60 + 1));
    SAYS("60m", timerText(3600));
    SAYS("90m", timerText(5400));
    SAYS("1h 40m", timerText(6000));
    SAYS("4h", timerText(4 * 3600));
}

void test_slider() {
    FanControls c;
    const View off = a(Mode::off, 0, false);
    TEST_ASSERT_FALSE(c.release().has_value());
    c.drag(4), c.drag(7);
    const View seen = c.over(off);  // it looks like Manual while it's being dragged
    TEST_ASSERT_TRUE(seen.mode == Mode::manual && seen.speed == 7 && seen.running && seen.lidOpen);
    TEST_ASSERT_FALSE(c.steps().has_value());  // not until it's let go
    const auto q = c.release();
    TEST_ASSERT_TRUE(q && q->speed == 7 && !q->mode && !q->setTemp && !q->timerMin);
    TEST_ASSERT_FALSE(c.release().has_value());
    TEST_ASSERT_TRUE(c.over(off).mode == Mode::off);
}

/// Each tap is asked for as it comes, counting from the one before.
void test_each_tap_is_asked_at_once() {
    FanControls c;
    View v = a(Mode::automatic, 3);
    TEST_ASSERT_FALSE(c.steps().has_value());
    for (int want : {73, 74, 75}) {
        c.stepSet(1, v);
        const auto q = c.steps();
        TEST_ASSERT_TRUE(q && q->setTemp == want && !q->mode && !q->speed && !q->timerMin);
        TEST_ASSERT_FALSE(c.steps().has_value());
        v.setTemp = want;  // what the hub answers
    }
    v.setTemp = fan::kWarmest;
    c.stepSet(1, v);
    TEST_ASSERT_EQUAL(fan::kWarmest, c.over(v).setTemp);
}

void test_timer_steps_from_the_time_left() {
    FanControls c;
    View v = a(Mode::manual, 6);
    v.timerLeftS = 37 * 60;
    c.stepTimer(true, v);
    TEST_ASSERT_EQUAL(40 * 60, c.over(v).timerLeftS);
    c.stepTimer(true, v);
    const auto q = c.steps();
    TEST_ASSERT_TRUE(q && q->timerMin == 45);
    c.stepTimer(true, v, true);  // held a while
    TEST_ASSERT_EQUAL(45 * 60, c.over(v).timerLeftS);
    c.stepTimer(true, v, true);
    TEST_ASSERT_EQUAL(60 * 60, c.over(v).timerLeftS);
    c.drop();
    v.timerLeftS = 5 * 60;
    c.stepTimer(false, v);
    const auto off = c.steps();
    TEST_ASSERT_TRUE(off && off->timerMin == 0);
}

/// Held down, the steps add up; only where it ended is asked for.
void test_held_asks_once() {
    FanControls c;
    const View v = a(Mode::automatic, 3);
    for (int i = 0; i < 100; i++) c.stepSet(1, v);
    TEST_ASSERT_EQUAL(fan::kWarmest, c.over(v).setTemp);
    TEST_ASSERT_TRUE(c.steps()->setTemp == fan::kWarmest);
    TEST_ASSERT_FALSE(c.steps().has_value());
}

void test_leaving_drops_what_wasnt_asked() {
    FanControls c;
    const View v = a(Mode::automatic, 3);
    c.stepSet(1, v), c.drag(3);
    c.drop();
    TEST_ASSERT_FALSE(c.steps().has_value() || c.release().has_value());
    TEST_ASSERT_EQUAL(72, c.over(v).setTemp);
}

// ---- The dashboard

Dashboard dash(const View& v) {
    VanState s;
    s.fan = v, s.fanAt = T;
    s.air = Air{890, 22.0, 47.0};
    s.airAt = T;
    return makeDashboard(s, T);
}

void test_tile() {
    View v = a(Mode::automatic, 3);
    v.watts = 8;
    const StateCard c = dash(v).fan;
    SAYS("Running", c.state.word);
    SAYS("Auto 72°", c.state.line);
    SAYS("8 W", c.state.note);
    TEST_ASSERT_EQUAL(3, c.state.bar);
    TEST_ASSERT_TRUE(c.heard && !c.stale);
}

void test_the_air_and_no_fan() {
    const Dashboard d = dash(a(Mode::off, 0, false));
    SAYS("Good", d.air.value);
    SAYS("890 ppm", d.air.left);
    SAYS("47% humidity", d.air.right);
    VanState s;
    TEST_ASSERT_FALSE(makeDashboard(s, T).fan.heard);  // its card stays, without a reading
    s.air = Air{2100, 22.0, 47.0}, s.airAt = T;
    TEST_ASSERT_TRUE(makeDashboard(s, T).air.tone == Tone::bad);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_manual);
    RUN_TEST(test_manual_lid_closed);
    RUN_TEST(test_auto);
    RUN_TEST(test_auto_waiting);
    RUN_TEST(test_vent_and_off);
    RUN_TEST(test_never_heard_and_stale);
    RUN_TEST(test_why_it_didnt_happen);
    RUN_TEST(test_timer_words);
    RUN_TEST(test_slider);
    RUN_TEST(test_each_tap_is_asked_at_once);
    RUN_TEST(test_timer_steps_from_the_time_left);
    RUN_TEST(test_held_asks_once);
    RUN_TEST(test_leaving_drops_what_wasnt_asked);
    RUN_TEST(test_tile);
    RUN_TEST(test_the_air_and_no_fan);
    return UNITY_END();
}
