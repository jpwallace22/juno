#include <unity.h>

#include "peak.h"

void setUp() {}
void tearDown() {}

void test_held_for_a_few_seconds_then_gone() {
    board::Peak p;
    TEST_ASSERT_EQUAL(0, p.highest());
    for (uint32_t t = 0; t <= 20'000; t += 300) {
        p.add(t == 9000 ? 1400 : 20, t);
        if (t >= 9000 && t < 11'500) TEST_ASSERT_EQUAL(1400, p.highest());
        if (t < 9000 || t > 12'100) TEST_ASSERT_EQUAL(20, p.highest());
    }
}

void test_a_gap_forgets() {
    board::Peak p;
    p.add(1400, 1000);
    p.add(-30, 60'000);
    TEST_ASSERT_EQUAL(-30, p.highest());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_held_for_a_few_seconds_then_gone);
    RUN_TEST(test_a_gap_forgets);
    return UNITY_END();
}
