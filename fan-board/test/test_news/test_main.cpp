// What the hub is told at once, without waiting for the next second (lib/board news.h).
#include <unity.h>

#include "news.h"

using fanlink::Report;

void setUp() {}
void tearDown() {}

Report at(double amps) {
    Report r;
    r.millivolts = 13000, r.boot = 1, r.lastPress = 5, r.sensor = true;
    r.shunt = int16_t(amps * 4000);  // 10 mOhm, 2.5 uV
    return r;
}

void test_presses_and_lights() {
    const Report was = at(0.5);
    TEST_ASSERT_FALSE(board::news(was, was));
    Report r = was;
    r.lastPress++;
    TEST_ASSERT_TRUE(board::news(r, was));
    r = was, r.autoLight = true;
    TEST_ASSERT_TRUE(board::news(r, was));
    r = was, r.wifi = true;
    TEST_ASSERT_TRUE(board::news(r, was));
    r = was, r.trial = true;
    TEST_ASSERT_TRUE(board::news(r, was));
    r = was, r.sensor = false;
    TEST_ASSERT_TRUE(board::news(r, was));
    r = was, r.millivolts += 300;  // the battery's voltage can wait
    TEST_ASSERT_FALSE(board::news(r, was));
}

void test_the_fan_starting_and_stopping() {
    TEST_ASSERT_TRUE(board::news(at(0.15), at(0.02)));  // speed 1, the least it runs at
    TEST_ASSERT_TRUE(board::news(at(1.3), at(0.02)));
    TEST_ASSERT_TRUE(board::news(at(0.02), at(0.15)));
    TEST_ASSERT_TRUE(board::news(at(0.13), at(0.02)));  // the lid's motor
}

void test_a_change_of_speed() {
    const double amps[] = {0.15, 0.28, 0.49, 0.86, 1.25, 1.5, 1.8, 2.4, 3.1, 3.9};
    for (int s = 0; s < 9; s++) {
        TEST_ASSERT_TRUE(board::news(at(amps[s + 1]), at(amps[s])));
        TEST_ASSERT_TRUE(board::news(at(amps[s]), at(amps[s + 1])));
    }
}

void test_running_steadily_is_not_news() {
    for (double a : {0.02, 0.15, 0.5, 1.5, 3.9})
        for (double wobble : {-0.04, 0.04}) TEST_ASSERT_FALSE(board::news(at(a * (1 + wobble)), at(a)));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_presses_and_lights);
    RUN_TEST(test_the_fan_starting_and_stopping);
    RUN_TEST(test_a_change_of_speed);
    RUN_TEST(test_running_steadily_is_not_news);
    return UNITY_END();
}
