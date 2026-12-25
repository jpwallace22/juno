// When the fan board's Wi-Fi is on (lib/board window.h).
#include <unity.h>

#include <initializer_list>

#include "window.h"

using namespace board;

void setUp() {}
void tearDown() {}

void test_off_until_asked() {
    Window w;
    for (uint64_t t = 0; t < 60ull * 24 * 3600 * 1000; t += 60000)
        TEST_ASSERT_FALSE(w.on(uint32_t(t), false));  // 60 days
}

void test_ten_minutes_from_the_last_ask() {
    for (uint32_t start : {0u, 5000u, 0xFFFFFF00u}) {  // also as the clock wraps
        Window w;
        w.ask(start);
        TEST_ASSERT_TRUE(w.on(start, false));
        TEST_ASSERT_TRUE(w.on(start + kWindowMs - 1, false));
        w.ask(start + kWindowMs - 1);
        TEST_ASSERT_TRUE(w.on(start + 2 * kWindowMs - 2, false));
        TEST_ASSERT_FALSE(w.on(start + 2 * kWindowMs - 1, false));
    }
}

void test_once_off_it_stays_off() {
    Window w;
    w.ask(1000);
    for (uint64_t t = 1000 + kWindowMs; t < 60ull * 24 * 3600 * 1000; t += 60000)
        TEST_ASSERT_FALSE(w.on(uint32_t(t), false));
    w.ask(77);
    TEST_ASSERT_TRUE(w.on(78, false));
}

void test_on_throughout_a_trial() {
    Window w;
    TEST_ASSERT_TRUE(w.on(0, true));
    TEST_ASSERT_TRUE(w.on(3 * kWindowMs, true));
    TEST_ASSERT_FALSE(w.on(3 * kWindowMs + 1, false));
    w.ask(4 * kWindowMs);  // asked during the trial: the rest of the ten minutes still stands after it
    TEST_ASSERT_TRUE(w.on(4 * kWindowMs + 1, true));
    TEST_ASSERT_TRUE(w.on(4 * kWindowMs + 2, false));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_off_until_asked);
    RUN_TEST(test_ten_minutes_from_the_last_ask);
    RUN_TEST(test_once_off_it_stays_off);
    RUN_TEST(test_on_throughout_a_trial);
    return UNITY_END();
}
