// The fan's buttons (lib/board press.h): the right pins, for the right time, one press at a time, never stuck.
#include <unity.h>

#include <vector>

#include "press.h"

using namespace board;

void setUp() {}
void tearDown() {}

struct Hold {
    uint8_t pins;
    uint32_t from, to;
    uint32_t ms() const { return to - from; }
};

/// Runs the presser on a simulated clock, woken only when it asks to be (as the board's timer does).
struct Bench {
    Presser p;
    uint32_t now;
    uint8_t pins = 0;
    std::vector<Hold> holds;

    explicit Bench(uint32_t start = 1000) : now(start) { apply(); }
    void apply() {
        const uint8_t next = p.tick(now);
        if (next == pins) return;
        if (pins) holds.back().to = now;
        if (next) holds.push_back({next, now, now});
        pins = next;
    }
    Answer press(uint32_t n, Button b) {
        const Answer a = p.press(n, b, now);
        apply();
        return a;
    }
    void run(uint32_t ms) {
        const uint32_t end = now + ms;
        while (true) {
            const auto d = p.due(now);
            if (!d || *d > end - now) break;
            now += *d;
            apply();
        }
        now = end;
    }
};

void test_nothing_held_at_start() {
    Bench b;
    TEST_ASSERT_EQUAL(0, b.pins);
    TEST_ASSERT_EQUAL(0, b.p.lastDone());
    TEST_ASSERT_FALSE(b.p.busy());
    TEST_ASSERT_FALSE(b.p.due(b.now).has_value());
}

void test_each_button() {
    const struct { Button b; uint8_t pins; uint32_t ms; } all[] = {
        {Button::power, kPower, 750},     {Button::faster, kFaster, 150},
        {Button::slower, kSlower, 150},   {Button::direction, kDirection, 150},
        {Button::automatic, kAuto, 150},  {Button::hold, kAuto, 3500},
        {Button::lid, kFaster | kSlower, 150},  // both together, down and up at the same moment
    };
    Bench b;
    uint32_t n = 0;
    for (const auto& c : all) {
        TEST_ASSERT_TRUE(b.press(++n, c.b) == Answer::pressing);
        TEST_ASSERT_EQUAL(c.pins, b.pins);
        TEST_ASSERT_TRUE(b.p.busy());
        TEST_ASSERT_EQUAL(n - 1, b.p.lastDone());  // not done until it's released
        b.run(c.ms - 1);
        TEST_ASSERT_EQUAL(c.pins, b.pins);
        b.run(1);
        TEST_ASSERT_EQUAL(0, b.pins);
        TEST_ASSERT_EQUAL(n, b.p.lastDone());
        TEST_ASSERT_FALSE(b.p.busy());
        b.run(1000);
    }
    TEST_ASSERT_EQUAL(7, b.holds.size());
}

void test_as_fast_as_it_goes() {
    // Ten degrees: the next press sent the moment the last is done.
    Bench b;
    const uint32_t start = b.now;
    for (uint32_t n = 1; n <= 10; n++) {
        TEST_ASSERT_TRUE(b.press(n, Button::faster) == Answer::pressing);
        while (b.p.lastDone() != n) b.run(1);
    }
    TEST_ASSERT_EQUAL(10, b.holds.size());
    for (size_t i = 0; i < 10; i++) {
        TEST_ASSERT_EQUAL(150, b.holds[i].ms());
        if (i) TEST_ASSERT_EQUAL(300, b.holds[i].from - b.holds[i - 1].to);
    }
    TEST_ASSERT_EQUAL(10 * 150 + 9 * 300, b.now - start);
}

void test_one_at_a_time() {
    Bench b;
    b.press(1, Button::hold);
    b.run(500);
    TEST_ASSERT_TRUE(b.press(2, Button::power) == Answer::busy);
    TEST_ASSERT_EQUAL(kAuto, b.pins);
    b.run(5000);
    TEST_ASSERT_EQUAL(1, b.holds.size());
    TEST_ASSERT_EQUAL(3500, b.holds[0].ms());
    TEST_ASSERT_TRUE(b.press(2, Button::power) == Answer::pressing);  // and then it's welcome
    b.run(100);
    b.press(3, Button::faster);
    TEST_ASSERT_EQUAL(kPower, b.pins);
}

void test_same_number_is_never_pressed_twice() {
    Bench b;
    b.press(7, Button::lid);
    b.run(50);
    TEST_ASSERT_TRUE(b.press(7, Button::lid) == Answer::already);  // sent again while under way
    b.run(1000);
    TEST_ASSERT_TRUE(b.press(7, Button::lid) == Answer::already);  // and after
    TEST_ASSERT_TRUE(b.press(6, Button::lid) == Answer::refused);  // a straggler
    b.run(1000);
    TEST_ASSERT_EQUAL(1, b.holds.size());
    TEST_ASSERT_EQUAL(150, b.holds[0].ms());
    TEST_ASSERT_EQUAL(7, b.p.lastDone());
}

void test_waiting_out_the_gap_counts_as_under_way() {
    Bench b;
    b.press(1, Button::faster), b.run(150);
    TEST_ASSERT_TRUE(b.press(2, Button::slower) == Answer::pressing);
    TEST_ASSERT_EQUAL(0, b.pins);  // not yet
    TEST_ASSERT_TRUE(b.p.busy());
    TEST_ASSERT_TRUE(b.press(2, Button::slower) == Answer::already);
    TEST_ASSERT_TRUE(b.press(3, Button::slower) == Answer::busy);
    TEST_ASSERT_EQUAL(1, b.p.lastDone());
    b.run(300);
    TEST_ASSERT_EQUAL(kSlower, b.pins);
}

void test_no_such_button() {
    Bench b;
    TEST_ASSERT_TRUE(b.press(1, Button::none) == Answer::refused);
    TEST_ASSERT_TRUE(b.press(1, Button(99)) == Answer::refused);
    TEST_ASSERT_TRUE(b.press(0, Button::faster) == Answer::refused);  // 0 means "none yet"
    b.run(1000);
    TEST_ASSERT_EQUAL(0, b.holds.size());
}

void test_timing_can_be_set() {
    Bench b;
    Timing t;
    t.tap = 100, t.gap = 150, t.power = 200;
    b.press(1, Button::faster);
    b.p.set(t);
    b.run(1000);
    TEST_ASSERT_EQUAL(150, b.holds[0].ms());  // the press under way keeps its own
    b.press(2, Button::faster), b.run(100), b.press(3, Button::power), b.run(1000);
    TEST_ASSERT_EQUAL(100, b.holds[1].ms());
    TEST_ASSERT_EQUAL(150, b.holds[2].from - b.holds[1].to);
    TEST_ASSERT_EQUAL(200, b.holds[2].ms());
}

void test_never_stuck_whatever_the_timing() {
    Timing t;
    t.tap = t.power = t.hold = t.gap = 65535;
    Bench b;
    b.p.set(t);
    b.press(1, Button::power), b.run(kLongestPress);
    TEST_ASSERT_EQUAL(0, b.pins);
    b.press(2, Button::hold), b.run(2 * kLongestPress);
    TEST_ASSERT_EQUAL(0, b.pins);
    TEST_ASSERT_EQUAL(2, b.p.lastDone());
    t = Timing();
    t.tap = 0;
    Bench z;
    z.p.set(t);
    z.press(1, Button::faster), z.run(10);
    TEST_ASSERT_EQUAL(0, z.pins);
    TEST_ASSERT_EQUAL(1, z.p.lastDone());
}

void test_a_late_timer_still_releases() {
    Bench b;
    b.press(1, Button::faster);
    b.now += 4000;  // nothing ran meanwhile
    b.apply();
    TEST_ASSERT_EQUAL(0, b.pins);
    TEST_ASSERT_EQUAL(1, b.p.lastDone());
    TEST_ASSERT_TRUE(b.press(2, Button::faster) == Answer::pressing);
    TEST_ASSERT_EQUAL(0, b.pins);  // the gap counts from when it was really released
    b.run(300);
    TEST_ASSERT_EQUAL(kFaster, b.pins);
}

void test_across_the_clock_wrapping() {
    for (uint32_t before : {0u, 50u, 200u, 400u}) {  // the board's ms clock starts over after 49.7 days
        Bench b(0u - before);
        b.press(1, Button::faster), b.run(150);
        b.press(2, Button::slower), b.run(1000);
        TEST_ASSERT_EQUAL(2, b.holds.size());
        TEST_ASSERT_EQUAL(150, b.holds[0].ms());
        TEST_ASSERT_EQUAL(300, b.holds[1].from - b.holds[0].to);
        TEST_ASSERT_EQUAL(150, b.holds[1].ms());
        TEST_ASSERT_EQUAL(0, b.pins);
    }
    Bench late;  // idle for half the clock's range: no phantom gap
    late.press(1, Button::faster), late.run(200);
    late.now += 0x90000000u;
    late.press(2, Button::faster);
    TEST_ASSERT_EQUAL(kFaster, late.pins);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_held_at_start);
    RUN_TEST(test_each_button);
    RUN_TEST(test_as_fast_as_it_goes);
    RUN_TEST(test_one_at_a_time);
    RUN_TEST(test_same_number_is_never_pressed_twice);
    RUN_TEST(test_waiting_out_the_gap_counts_as_under_way);
    RUN_TEST(test_no_such_button);
    RUN_TEST(test_timing_can_be_set);
    RUN_TEST(test_never_stuck_whatever_the_timing);
    RUN_TEST(test_a_late_timer_still_releases);
    RUN_TEST(test_across_the_clock_wrapping);
    return UNITY_END();
}
