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
    SAYS("6", p.hero); SAYS("Speed", p.heroWord);
    SAYS("Air out", p.readings); SAYS("Lid open", p.lid);
    SAYS("23 W", p.watts); SAYS("45m left", p.timerLeft); SAYS("45m", p.timer);
    TEST_ASSERT_EQUAL(6, p.speed);
    TEST_ASSERT_TRUE(p.canSpeed && p.canAir && p.canLid && p.canTimer && !p.canSet);
}

void test_manual_lid_closed() {
    const FanPage p = page(a(Mode::manual, 6, false));
    SAYS("Recirc", p.readings); SAYS("Lid closed", p.lid);
    TEST_ASSERT_TRUE(!p.canAir && p.canLid);
    SAYS("", p.timerLeft); SAYS("Off", p.timer);
}

void test_auto() {
    View v = a(Mode::automatic, 3);
    v.airOut = false;
    const FanPage p = page(v);
    SAYS("72°", p.hero); SAYS("Set temperature", p.heroWord); SAYS("72°", p.set);
    SAYS("Speed 3  Air in", p.readings);
    TEST_ASSERT_EQUAL(3, p.speed);  // it still reads, but it's locked
    TEST_ASSERT_TRUE(!p.canSpeed && p.canAir && !p.canLid && p.canSet && !p.canTimer);
}

void test_auto_waiting() {
    const FanPage p = page(a(Mode::automatic, 0, false));
    SAYS("72°", p.hero); SAYS("Speed 0  Standby", p.readings); SAYS("Lid closed", p.lid);
    TEST_ASSERT_TRUE(!p.canAir && p.canSet);
}

void test_vent_and_off() {
    const FanPage vent = page(a(Mode::vent)), off = page(a(Mode::off, 0, false));
    SAYS("Vent", vent.hero); SAYS("Fan stopped", vent.heroWord); SAYS("Lid open", vent.lid); SAYS("", vent.readings);
    SAYS("Off", off.hero); SAYS("Fan stopped", off.heroWord); SAYS("Lid closed", off.lid); SAYS("0 W", off.watts);
    for (const FanPage& p : {vent, off})  // moving the slider starts Manual; the rest is dimmed
        TEST_ASSERT_TRUE(p.canSpeed && !p.canAir && !p.canLid && !p.canSet && !p.canTimer && p.speed == 0);
}

void test_never_heard_and_stale() {
    const FanPage none = makeFanPage(std::nullopt, 0, T);
    TEST_ASSERT_FALSE(none.known);
    SAYS("–", none.hero);
    TEST_ASSERT_TRUE(!none.canSpeed && !none.canAir && !none.canLid && !none.canSet && !none.canTimer);
    const FanPage old = makeFanPage(a(Mode::manual, 6), T, T + 5 * kMinute);
    TEST_ASSERT_TRUE(old.known && old.stale);
    SAYS("5m", old.age); SAYS("6", old.hero);
}

void test_why_it_didnt_happen() {
    View v = a(Mode::vent);
    v.note = "no change";
    SAYS("no change", page(v).note);
}

void test_timer_words() {
    SAYS("Off", timerText(0)); SAYS("1m", timerText(1)); SAYS("15m", timerText(900)); SAYS("38m", timerText(37 * 60 + 1));
    SAYS("60m", timerText(3600)); SAYS("90m", timerText(5400)); SAYS("1h 40m", timerText(6000)); SAYS("4h", timerText(4 * 3600));
}

void test_slider() {
    FanControls c;
    const View off = a(Mode::off, 0, false);
    TEST_ASSERT_FALSE(c.release().has_value());
    c.drag(4), c.drag(7);
    const View seen = c.over(off);  // it looks like Manual while it's being dragged
    TEST_ASSERT_TRUE(seen.mode == Mode::manual && seen.speed == 7 && seen.running && seen.lidOpen);
    TEST_ASSERT_FALSE(c.due(T + kMinute).has_value());  // not until it's let go
    const auto q = c.release();
    TEST_ASSERT_TRUE(q && q->speed == 7 && !q->mode && !q->setTemp && !q->timerMin);
    TEST_ASSERT_FALSE(c.release().has_value());
    TEST_ASSERT_TRUE(c.over(off).mode == Mode::off);
}

void test_set_temperature_waits_for_the_last_tap() {
    FanControls c;
    const View v = a(Mode::automatic, 3);
    c.stepSet(1, v, T), c.stepSet(1, v, T + 1000), c.stepSet(1, v, T + 2000);
    TEST_ASSERT_EQUAL(75, c.over(v).setTemp);
    TEST_ASSERT_FALSE(c.due(T + 3400).has_value());
    const auto q = c.due(T + 3500);
    TEST_ASSERT_TRUE(q && q->setTemp == 75 && !q->mode && !q->speed);
    TEST_ASSERT_FALSE(c.due(T + 9000).has_value());
    View hot = v;
    hot.setTemp = fan::kWarmest;
    c.stepSet(1, hot, T);
    TEST_ASSERT_EQUAL(fan::kWarmest, c.over(hot).setTemp);
}

void test_timer_steps_from_the_time_left() {
    FanControls c;
    View v = a(Mode::manual, 6);
    v.timerLeftS = 37 * 60;
    c.stepTimer(true, v, T);
    TEST_ASSERT_EQUAL(40 * 60, c.over(v).timerLeftS);
    c.stepTimer(true, v, T + 100);
    const auto q = c.due(T + 1600);
    TEST_ASSERT_TRUE(q && q->timerMin == 45);
    c.stepTimer(true, v, T, true);  // held a while
    TEST_ASSERT_EQUAL(45 * 60, c.over(v).timerLeftS);
    c.stepTimer(true, v, T, true);
    TEST_ASSERT_EQUAL(60 * 60, c.over(v).timerLeftS);
    c.drop();
    v.timerLeftS = 5 * 60;
    c.stepTimer(false, v, T);
    const auto off = c.due(T + 1500);
    TEST_ASSERT_TRUE(off && off->timerMin == 0);
}

/// Held down for as long as you like, the end of the range included: nothing goes out until it's let go.
void test_nothing_is_asked_while_held() {
    FanControls c;
    const View v = a(Mode::automatic, 3);
    for (Millis t = 0; t < 20 * kSecond; t += 100) {
        c.stepSet(1, v, T + t);
        TEST_ASSERT_FALSE(c.due(T + t + 90).has_value());
    }
    TEST_ASSERT_EQUAL(fan::kWarmest, c.over(v).setTemp);
    TEST_ASSERT_TRUE(c.due(T + 22 * kSecond)->setTemp == fan::kWarmest);
}

void test_leaving_drops_what_wasnt_asked() {
    FanControls c;
    const View v = a(Mode::automatic, 3);
    c.stepSet(1, v, T), c.drag(3);
    c.drop();
    TEST_ASSERT_FALSE(c.due(T + kMinute).has_value() || c.release().has_value());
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
    Cell c = dash(v).fan;
    SAYS("72°", c.value); SAYS("set", c.unit); SAYS("Auto  Speed 3", c.left); SAYS("8 W", c.right);
    TEST_ASSERT_TRUE(c.heard && !c.stale && !c.word);
    SAYS("Auto  Standby", dash(a(Mode::automatic, 0, false)).fan.left);
    v = a(Mode::manual, 6);
    c = dash(v).fan;
    SAYS("6", c.value); SAYS("speed", c.unit); SAYS("Manual  Air out", c.left);
    v.timerLeftS = 45 * 60;
    SAYS("Manual  45m left", dash(v).fan.left);
    c = dash(a(Mode::vent)).fan;
    SAYS("Vent", c.value); SAYS("Fan stopped", c.left);
    TEST_ASSERT_TRUE(c.word);
}

void test_air_moves_into_inside() {
    const Dashboard d = dash(a(Mode::off, 0, false));
    SAYS("Air good", d.inside.subWord); SAYS("890 ppm", d.inside.subLeft); SAYS("47% RH", d.inside.subRight);
    VanState s;
    TEST_ASSERT_FALSE(makeDashboard(s, T).fan.heard);  // its card stays, without a reading
    s.air = Air{2100, 22.0, 47.0}, s.airAt = T;
    TEST_ASSERT_TRUE(makeDashboard(s, T).inside.subTone == Tone::bad);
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
    RUN_TEST(test_set_temperature_waits_for_the_last_tap);
    RUN_TEST(test_timer_steps_from_the_time_left);
    RUN_TEST(test_nothing_is_asked_while_held);
    RUN_TEST(test_leaving_drops_what_wasnt_asked);
    RUN_TEST(test_tile);
    RUN_TEST(test_air_moves_into_inside);
    return UNITY_END();
}
