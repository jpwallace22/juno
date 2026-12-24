// Holding down a - or + button (lib/core hold.h).
#include <unity.h>

#include "hold.h"

using namespace hub;
using Kind = Hold::Kind;

void setUp() {}
void tearDown() {}

constexpr Millis T = kMinute;
struct Count {
    int steps = 0, big = 0;
};
/// Held for a while, looked at every `every` ms.
Count hold(Kind k, Millis lasts, Millis every = 20) {
    Hold h;
    h.press(k, T);
    Count c;
    for (Millis t = 0; t <= lasts; t += every) {
        const auto s = h.held(T + t);
        c.steps += s.now, c.big += s.now && s.big;
    }
    return c;
}

void test_a_tap_is_one_step() {
    Hold h;
    h.press(Kind::timer, T);
    TEST_ASSERT_FALSE(h.held(T + 100).now || h.held(T + 390).now);
    TEST_ASSERT_TRUE(h.release());
    TEST_ASSERT_FALSE(h.release());  // once
    TEST_ASSERT_FALSE(h.held(T + 5000).now);
}

void test_held_it_repeats_and_letting_go_adds_nothing() {
    Hold h;
    h.press(Kind::degrees, T);
    TEST_ASSERT_TRUE(h.held(T + 400).now);
    TEST_ASSERT_FALSE(h.held(T + 420).now);
    TEST_ASSERT_FALSE(h.release());
    TEST_ASSERT_FALSE(h.held(T + 600).now);
    h.press(Kind::degrees, T + 700);  // and the next tap is a tap again
    TEST_ASSERT_TRUE(h.release());
}

void test_how_fast() {
    // 8 a second from 0.4 s to 2 s; then the timer's steps are big, and the degrees come 12 a second.
    TEST_ASSERT_INT_WITHIN(1, 13, hold(Kind::timer, 1980).steps);
    TEST_ASSERT_EQUAL(0, hold(Kind::timer, 1980).big);
    TEST_ASSERT_INT_WITHIN(1, 8, hold(Kind::timer, 3000).big);
    TEST_ASSERT_INT_WITHIN(1, 13, hold(Kind::degrees, 1980).steps);
    TEST_ASSERT_INT_WITHIN(2, 25, hold(Kind::degrees, 3000).steps);
    TEST_ASSERT_EQUAL(0, hold(Kind::degrees, 9000).big);
}

void test_a_slow_screen_doesnt_make_it_jump() {
    TEST_ASSERT_EQUAL(1, hold(Kind::degrees, 1000, 1000).steps);
    Hold h;
    h.press(Kind::degrees, T);
    TEST_ASSERT_TRUE(h.held(T + 3000).now);  // a second late: one step, and the next at its usual distance
    TEST_ASSERT_FALSE(h.held(T + 3020).now);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_a_tap_is_one_step);
    RUN_TEST(test_held_it_repeats_and_letting_go_adds_nothing);
    RUN_TEST(test_how_fast);
    RUN_TEST(test_a_slow_screen_doesnt_make_it_jump);
    return UNITY_END();
}
