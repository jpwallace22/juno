// The longest waits of the hub's urgent work (lib/core longest_waits.h).
#include <unity.h>

#include "longest_waits.h"

using namespace hub;
using Kind = LongestWaits::Kind;

void setUp() {}
void tearDown() {}

void test_the_longest_is_kept_and_cleared_once_reported() {
    LongestWaits w;
    w.add(Kind::turn, 2480), w.add(Kind::turn, 900), w.add(Kind::radioReading, 210), w.add(Kind::press, 3350);
    w.add(Kind::loop, 3104, "server"), w.add(Kind::loop, 80, "dish");
    TEST_ASSERT_FALSE(w.hourly(kHour - 1).has_value());
    TEST_ASSERT_EQUAL_STRING("loop 3104 ms (server), radio press 0, reading 210, turn 2480, press 3350",
                             w.hourly(kHour).value_or("").c_str());
    TEST_ASSERT_EQUAL_STRING("loop 0 ms, radio press 0, reading 0, turn 0, press 0", w.describe().c_str());
}

void test_an_hour_with_nothing_long_says_nothing_and_starts_again() {
    LongestWaits w;
    w.add(Kind::loop, LongestWaits::kWorthALine, "wifi");
    TEST_ASSERT_FALSE(w.hourly(kHour).has_value());
    w.add(Kind::radioPress, LongestWaits::kWorthALine + 1);
    TEST_ASSERT_FALSE(w.hourly(2 * kHour - 1).has_value());
    TEST_ASSERT_EQUAL_STRING("loop 0 ms, radio press 251, reading 0, turn 0, press 0",
                             w.hourly(2 * kHour).value_or("").c_str());
}

void test_a_pass_names_its_slowest_part() {
    LongestWaits w;
    LoopTimer t(w);
    t.pass(1000);  // nothing before it to time
    t.part("wifi", 1000), t.part("server", 1005), t.part("phones", 1705), t.part("rest", 1755);
    TEST_ASSERT_EQUAL_STRING("loop 0 ms, radio press 0, reading 0, turn 0, press 0", w.describe().c_str());
    t.pass(1775);
    TEST_ASSERT_EQUAL_STRING("loop 775 ms (server), radio press 0, reading 0, turn 0, press 0", w.describe().c_str());
    t.part("dish", 1775);  // the last part of a pass counts too, and a quicker pass changes nothing
    t.pass(2475);
    TEST_ASSERT_EQUAL_STRING("loop 775 ms (server), radio press 0, reading 0, turn 0, press 0", w.describe().c_str());
    t.part("dish", 2475);
    t.pass(4000);
    TEST_ASSERT_EQUAL_STRING("loop 1525 ms (dish), radio press 0, reading 0, turn 0, press 0", w.describe().c_str());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_the_longest_is_kept_and_cleared_once_reported);
    RUN_TEST(test_an_hour_with_nothing_long_says_nothing_and_starts_again);
    RUN_TEST(test_a_pass_names_its_slowest_part);
    return UNITY_END();
}
