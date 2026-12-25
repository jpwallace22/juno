// What the board keeps to tell the hub.
#include <unity.h>

#include "notes.h"

using board::Notes;
using What = fanlink::Note::What;

void setUp() {}
void tearDown() {}

void test_told_oldest_first_with_their_age() {
    Notes n;
    TEST_ASSERT_FALSE(n.next(0).has_value());
    n.add(What::started, 4, 1'000);
    n.add(What::sensorLost, 0, 61'000);
    TEST_ASSERT_TRUE(n.next(121'000)->what == What::started);
    TEST_ASSERT_EQUAL(4, n.next(121'000)->value);
    TEST_ASSERT_EQUAL(120, n.next(121'000)->agoS);
    n.told();
    TEST_ASSERT_TRUE(n.next(121'000)->what == What::sensorLost);
    TEST_ASSERT_EQUAL(60, n.next(121'000)->agoS);
    n.told();
    TEST_ASSERT_FALSE(n.next(121'000).has_value());
}

void test_says_how_many_it_dropped() {
    Notes n;
    for (int i = 0; i < 11; i++) n.add(What::noWifi, i, 0);
    TEST_ASSERT_TRUE(n.next(0)->what == What::lost);
    TEST_ASSERT_EQUAL(3, n.next(0)->value);
    n.told();
    for (int i = 3; i < 11; i++) {
        TEST_ASSERT_EQUAL(i, n.next(0)->value);
        n.told();
    }
    TEST_ASSERT_FALSE(n.next(0).has_value());
}

void test_the_clock_wraps() {
    Notes n;
    n.add(What::hungUp, 0, 0xFFFFFC18);  // 1 s before it does, after 49.7 days
    TEST_ASSERT_EQUAL(3, n.next(2'000)->agoS);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_told_oldest_first_with_their_age);
    RUN_TEST(test_says_how_many_it_dropped);
    RUN_TEST(test_the_clock_wraps);
    return UNITY_END();
}
