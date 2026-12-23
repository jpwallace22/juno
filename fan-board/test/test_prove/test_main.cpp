// A new firmware on the fan's board keeps its place only if it can be updated again (lib/board prove.h).
#include <unity.h>

#include "prove.h"

using namespace board;

void setUp() {}
void tearDown() {}

/// Runs from `from` to `to` in 100 ms steps; the first verdict that isn't "wait", and when.
Verdict run(Prove& p, uint32_t from, uint32_t to, bool updatable, uint32_t* at = nullptr, bool asked = true) {
    for (uint32_t t = from; t != to; t += 100) {
        const Verdict v = p.update(t, updatable, asked);
        if (v != Verdict::wait) {
            if (at) *at = t;
            return v;
        }
    }
    return Verdict::wait;
}

void test_good_once_steadily_updatable() {
    Prove p(true);
    TEST_ASSERT_TRUE(run(p, 0, 5000, false) == Verdict::wait);
    uint32_t at = 0;
    TEST_ASSERT_TRUE(run(p, 5000, 60000, true, &at) == Verdict::good);
    TEST_ASSERT_EQUAL(5000 + kSteadyMs, at);
    TEST_ASSERT_TRUE(run(p, 60000, 2 * kProveWithinMs, false) == Verdict::wait);  // decided: Wi-Fi may go off
}

void test_a_flicker_is_not_enough() {
    Prove p(true);
    for (uint32_t t = 0; t < kProveWithinMs; t += 20000) {  // drops just short of long enough, every time
        TEST_ASSERT_TRUE(run(p, t, t + 19000, true) == Verdict::wait);
        TEST_ASSERT_TRUE(run(p, t + 19000, t + 20000, false) == Verdict::wait);
    }
    TEST_ASSERT_TRUE(run(p, kProveWithinMs, kProveWithinMs + 200, false) == Verdict::rollBack);
}

void test_rolls_back_if_never_online() {
    Prove p(true);
    uint32_t at = 0;
    TEST_ASSERT_TRUE(run(p, 0, 2 * kProveWithinMs, false, &at) == Verdict::rollBack);
    TEST_ASSERT_EQUAL(kProveWithinMs, at);
    TEST_ASSERT_TRUE(run(p, at + 100, 3 * kProveWithinMs, false) == Verdict::wait);  // said once
}

// Wi-Fi is off until asked for over Bluetooth, so a version whose Bluetooth is broken could never be updated.
void test_wifi_alone_is_not_enough() {
    Prove p(true);
    uint32_t at = 0;
    TEST_ASSERT_TRUE(run(p, 0, 2 * kProveWithinMs, true, &at, false) == Verdict::rollBack);
    TEST_ASSERT_EQUAL(kProveWithinMs, at);
}

void test_asked_once_is_enough_before_or_after_wifi() {
    Prove before(true), after(true);
    TEST_ASSERT_TRUE(before.update(0, false, true) == Verdict::wait);
    TEST_ASSERT_TRUE(run(before, 100, 60000, true, nullptr, false) == Verdict::good);
    TEST_ASSERT_TRUE(run(after, 0, 60000, true, nullptr, false) == Verdict::wait);
    TEST_ASSERT_TRUE(after.update(60000, true, true) == Verdict::good);
}

void test_an_established_firmware_is_left_alone() {
    Prove p(false);
    TEST_ASSERT_TRUE(run(p, 0, 3 * kProveWithinMs, false) == Verdict::wait);  // Space Beam off for days
    TEST_ASSERT_TRUE(run(p, 3 * kProveWithinMs, 4 * kProveWithinMs, true) == Verdict::wait);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_good_once_steadily_updatable);
    RUN_TEST(test_a_flicker_is_not_enough);
    RUN_TEST(test_rolls_back_if_never_online);
    RUN_TEST(test_wifi_alone_is_not_enough);
    RUN_TEST(test_asked_once_is_enough_before_or_after_wifi);
    RUN_TEST(test_an_established_firmware_is_left_alone);
    return UNITY_END();
}
