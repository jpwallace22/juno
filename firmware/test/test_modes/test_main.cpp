// Watching / idle (docs/HUB.md, "Watching and idle"), on a simulated clock.
#include <unity.h>

#include "modes.h"

using namespace hub;

void setUp() {}
void tearDown() {}

void test_starts_idle_and_watches_at_once() {
    ModeMachine m;
    TEST_ASSERT_TRUE(m.update(1 * kSecond, false) == Mode::idle);
    TEST_ASSERT_FALSE(m.changed());
    TEST_ASSERT_TRUE(m.update(2 * kSecond, true) == Mode::watching);
    TEST_ASSERT_TRUE(m.changed());
    TEST_ASSERT_EQUAL(kWatchingReadEvery, m.readEvery());
}

void test_grace_before_idle() {
    ModeMachine m;
    m.update(10 * kSecond, true);
    // The watcher leaves; still watching for 30 s.
    for (Millis t = 11 * kSecond; t < 40 * kSecond; t += kSecond)
        TEST_ASSERT_TRUE(m.update(t, false) == Mode::watching);
    TEST_ASSERT_TRUE(m.inGrace());
    TEST_ASSERT_TRUE(m.update(40 * kSecond, false) == Mode::idle);
    TEST_ASSERT_TRUE(m.changed());
    TEST_ASSERT_EQUAL(kIdleVisitEvery, m.readEvery());
}

void test_returning_watcher_cancels_grace() {
    ModeMachine m;
    m.update(0, true);
    m.update(20 * kSecond, false);
    TEST_ASSERT_TRUE(m.update(25 * kSecond, true) == Mode::watching);
    TEST_ASSERT_FALSE(m.changed());  // never left watching
    TEST_ASSERT_FALSE(m.inGrace());
    // The grace restarts from the last time someone was watching.
    TEST_ASSERT_TRUE(m.update(54 * kSecond, false) == Mode::watching);
    TEST_ASSERT_TRUE(m.update(55 * kSecond, false) == Mode::idle);
}

void test_end_grace() {
    ModeMachine m;
    m.update(100 * kSecond, true);
    m.update(101 * kSecond, false);
    m.endGrace();
    TEST_ASSERT_TRUE(m.update(102 * kSecond, false) == Mode::idle);
    m.update(103 * kSecond, true);
    m.endGrace();
    TEST_ASSERT_TRUE(m.update(104 * kSecond, true) == Mode::watching);  // a watcher still present wins
}

void test_end_grace_right_after_boot() {
    // Uptime under the grace period: skipping must not depend on how long the hub has been up.
    ModeMachine m;
    m.update(2 * kSecond, true);
    m.endGrace();
    TEST_ASSERT_TRUE(m.update(3 * kSecond, false) == Mode::idle);
}

void test_weeks_of_flapping() {
    // A watcher on for 10 s (seconds 0–9), off for 50 s, every minute for two weeks: watching from
    // second 0 until the grace runs out 30 s after second 9, so 39 s of each minute.
    ModeMachine m;
    int changes = 0;
    long watchingS = 0;
    for (Millis t = 0; t < 14 * 24 * 60 * kMinute; t += kSecond) {
        const bool watcher = (t / kSecond) % 60 < 10;
        if (m.update(t, watcher) == Mode::watching) watchingS++;
        if (m.changed()) changes++;
    }
    TEST_ASSERT_EQUAL(2 * 14 * 24 * 60, changes);
    TEST_ASSERT_EQUAL(39L * 14 * 24 * 60, watchingS);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_starts_idle_and_watches_at_once);
    RUN_TEST(test_grace_before_idle);
    RUN_TEST(test_returning_watcher_cancels_grace);
    RUN_TEST(test_end_grace);
    RUN_TEST(test_end_grace_right_after_boot);
    RUN_TEST(test_weeks_of_flapping);
    return UNITY_END();
}
