// Whose turn it is with the radio (radio_turns.h).
#include <unity.h>

#include "radio_turns.h"

using namespace hub;

void setUp() {}
void tearDown() {}

void test_free_radio_is_taken_at_once() {
    RadioTurns r;
    const auto a = r.ask(RadioFor::reading);
    TEST_ASSERT_TRUE(r.take(a));
    TEST_ASSERT_FALSE(r.take(a));  // a turn is had once
}

void test_one_at_a_time() {
    RadioTurns r;
    const auto a = r.ask(RadioFor::reading);
    TEST_ASSERT_TRUE(r.take(a));
    const auto b = r.ask(RadioFor::press);
    TEST_ASSERT_FALSE(r.take(b));  // even a press waits for the turn that has begun
    r.done();
    TEST_ASSERT_TRUE(r.take(b));
}

void test_a_press_goes_before_readings_that_asked_first() {
    RadioTurns r;
    TEST_ASSERT_TRUE(r.take(r.ask(RadioFor::reading)));
    const auto test = r.ask(RadioFor::test), reading = r.ask(RadioFor::reading), press = r.ask(RadioFor::press);
    r.done();
    TEST_ASSERT_FALSE(r.take(test));
    TEST_ASSERT_FALSE(r.take(reading));
    TEST_ASSERT_TRUE(r.take(press));
    r.done();
    TEST_ASSERT_FALSE(r.take(test));
    TEST_ASSERT_TRUE(r.take(reading));
    r.done();
    TEST_ASSERT_TRUE(r.take(test));
}

void test_equals_go_in_the_order_they_asked() {
    RadioTurns r;
    TEST_ASSERT_TRUE(r.take(r.ask(RadioFor::reading)));
    const auto first = r.ask(RadioFor::press), second = r.ask(RadioFor::press);
    r.done();
    TEST_ASSERT_FALSE(r.take(second));
    TEST_ASSERT_TRUE(r.take(first));
    r.done();
    TEST_ASSERT_TRUE(r.take(second));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_free_radio_is_taken_at_once);
    RUN_TEST(test_one_at_a_time);
    RUN_TEST(test_a_press_goes_before_readings_that_asked_first);
    RUN_TEST(test_equals_go_in_the_order_they_asked);
    return UNITY_END();
}
