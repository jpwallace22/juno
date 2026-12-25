// Who may press the fan's buttons over Bluetooth (lib/board session.h).
#include <unity.h>

#include <vector>

#include "session.h"

using namespace board;
using fanlink::Ask;
using fanlink::Result;

void setUp() {}
void tearDown() {}

std::array<uint8_t, 16> key(uint8_t first) {
    std::array<uint8_t, 16> k{};
    k[0] = first, k[15] = 0x55;
    return k;
}

struct Bench {
    std::vector<std::pair<uint32_t, Button>> pressed;
    Answer answer = Answer::pressing;
    std::optional<Timing> timing;
    int updates = 0;
    Session s;
    explicit Bench(std::optional<std::array<uint8_t, 16>> k = key(1))
        : s(
              k, [this](uint32_t n, Button b) { return pressed.push_back({n, b}), answer; },
              [this](const Timing& t) { timing = t; }, [this] { updates++; }) {}
    fanlink::Tell say(const Ask& a) {
        const auto b = fanlink::write(a);
        return s.received(b.d.data(), b.n);
    }
    Result hello(uint8_t first) {
        Ask a;
        a.secret = key(first);
        return say(a).result;
    }
    fanlink::Tell press(uint32_t n, uint8_t button) {
        Ask a;
        a.kind = Ask::Kind::press, a.number = n, a.button = button;
        return say(a);
    }
};

void test_the_hub_signs_in_and_presses() {
    Bench b;
    b.s.connected(1000);
    TEST_ASSERT_FALSE(b.s.signedIn());
    TEST_ASSERT_TRUE(b.hello(1) == Result::ok);
    TEST_ASSERT_TRUE(b.s.signedIn());
    const auto t = b.press(42, 7);
    TEST_ASSERT_TRUE(t.result == Result::ok && !t.report);
    TEST_ASSERT_EQUAL(42, t.number);
    TEST_ASSERT_EQUAL(1, b.pressed.size());
    TEST_ASSERT_TRUE(b.pressed[0] == std::make_pair(42u, Button::lid));
    TEST_ASSERT_FALSE(b.s.hangUp(1000 + 24 * 3600 * 1000));  // it may stay as long as it likes
}

void test_every_answer_gets_back() {
    Bench b;
    b.s.connected(0), b.hello(1);
    const std::pair<Answer, Result> all[] = {{Answer::pressing, Result::ok},
                                             {Answer::already, Result::already},
                                             {Answer::busy, Result::busy},
                                             {Answer::refused, Result::refused}};
    for (auto [a, r] : all) {
        b.answer = a;
        TEST_ASSERT_TRUE(b.press(1, 2).result == r);
    }
}

void test_nothing_without_the_secret() {
    Bench b;
    b.s.connected(0);
    TEST_ASSERT_TRUE(b.press(1, 1).result == Result::signInFirst);
    Ask t;
    t.kind = Ask::Kind::timing, t.tap = 1;
    TEST_ASSERT_TRUE(b.say(t).result == Result::signInFirst);
    t.kind = Ask::Kind::update;
    TEST_ASSERT_TRUE(b.say(t).result == Result::signInFirst);
    TEST_ASSERT_EQUAL(0, b.updates);
    TEST_ASSERT_TRUE(b.hello(2) == Result::wrongSecret);
    TEST_ASSERT_FALSE(b.s.signedIn());
    TEST_ASSERT_TRUE(b.press(1, 1).result == Result::signInFirst);
    TEST_ASSERT_TRUE(b.pressed.empty() && !b.timing);
    TEST_ASSERT_TRUE(b.s.hangUp(1));  // one try per connection
}

void test_a_later_connection_starts_locked() {
    Bench b;
    b.s.connected(0), b.hello(1), b.s.disconnected();
    TEST_ASSERT_FALSE(b.s.signedIn());
    TEST_ASSERT_FALSE(b.s.hangUp(100000));  // nobody there
    b.s.connected(200000);
    TEST_ASSERT_TRUE(b.press(1, 1).result == Result::signInFirst);
    TEST_ASSERT_FALSE(b.s.hangUp(200000));
    Bench w;  // and a wrong secret isn't held against the next one
    w.s.connected(0), w.hello(9), w.s.disconnected(), w.s.connected(10);
    TEST_ASSERT_FALSE(w.s.hangUp(11));
    TEST_ASSERT_TRUE(w.hello(1) == Result::ok);
}

void test_a_stranger_cant_hold_the_line() {
    for (uint32_t start : {0u, 0xFFFFFF00u}) {  // also as the clock wraps
        Bench b;
        b.s.connected(start);
        TEST_ASSERT_FALSE(b.s.hangUp(start + kSignInWithinMs - 1));
        TEST_ASSERT_TRUE(b.s.hangUp(start + kSignInWithinMs));
    }
}

void test_no_secret_set_up_lets_nobody_in() {
    Bench b{std::nullopt};
    b.s.connected(0);
    Ask zero;
    TEST_ASSERT_TRUE(b.say(zero).result == Result::wrongSecret);
    TEST_ASSERT_FALSE(b.s.signedIn());
}

void test_the_hub_asks_for_an_update() {
    Bench b;
    b.s.connected(0), b.hello(1);
    Ask a;
    a.kind = Ask::Kind::update;
    TEST_ASSERT_TRUE(b.say(a).result == Result::ok);
    TEST_ASSERT_EQUAL(1, b.updates);
    TEST_ASSERT_TRUE(b.pressed.empty() && !b.timing);
}

void test_timing_and_nonsense() {
    Bench b;
    b.s.connected(0), b.hello(1);
    Ask t;
    t.kind = Ask::Kind::timing, t.tap = 100, t.power = 200, t.hold = 3300, t.gap = 150;
    TEST_ASSERT_TRUE(b.say(t).result == Result::ok);
    TEST_ASSERT_TRUE(b.timing && b.timing->tap == 100 && b.timing->power == 200 && b.timing->hold == 3300 &&
                     b.timing->gap == 150);
    TEST_ASSERT_TRUE(b.timing->step == 100 && b.timing->stepGap == 150);  // from a hub that doesn't say: as the others
    t.step = 90, t.stepGap = 40;
    TEST_ASSERT_TRUE(b.say(t).result == Result::ok);
    TEST_ASSERT_TRUE(b.timing->tap == 100 && b.timing->gap == 150 && b.timing->step == 90 && b.timing->stepGap == 40);
    const uint8_t junk[] = {2, 1, 2};
    TEST_ASSERT_TRUE(b.s.received(junk, 3).result == Result::unreadable);
    TEST_ASSERT_TRUE(b.s.received(nullptr, 0).result == Result::unreadable);
    TEST_ASSERT_TRUE(b.press(5, 200).result == Result::refused);  // no such button: never passed on
    TEST_ASSERT_TRUE(b.press(5, 0).result == Result::refused);
    TEST_ASSERT_TRUE(b.pressed.empty());
    TEST_ASSERT_TRUE(b.s.signedIn());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_the_hub_signs_in_and_presses);
    RUN_TEST(test_every_answer_gets_back);
    RUN_TEST(test_nothing_without_the_secret);
    RUN_TEST(test_a_later_connection_starts_locked);
    RUN_TEST(test_a_stranger_cant_hold_the_line);
    RUN_TEST(test_no_secret_set_up_lets_nobody_in);
    RUN_TEST(test_the_hub_asks_for_an_update);
    RUN_TEST(test_timing_and_nonsense);
    return UNITY_END();
}
