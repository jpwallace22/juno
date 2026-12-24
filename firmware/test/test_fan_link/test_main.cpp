// The hub's connection to the fan's board, and what it remembers about the fan.
#include <unity.h>

#include "fan_link.h"
#include "fan_saved.h"

using namespace hub;
using namespace hub::fan;
using Do = LinkKeeper::Do;

void setUp() {}
void tearDown() {}

constexpr Millis T = kMinute;

Calibration calibrated() {
    Calibration c;
    c.volts = 13.2;
    for (int i = 1; i <= 10; i++) c.amps[i] = 0.2 * i * i / 4 + 0.2;
    return c;
}

void test_left_alone_when_nobody_needs_it() {
    LinkKeeper k;
    for (Millis t = T; t < T + kHour; t += kSecond) TEST_ASSERT_TRUE(k.next(t, false, false, false) == Do::nothing);
}

void test_held_while_watching_then_let_go() {
    LinkKeeper k;
    TEST_ASSERT_TRUE(k.next(T, false, false, true) == Do::open);
    TEST_ASSERT_TRUE(k.next(T + kHour, true, false, true) == Do::nothing);
    const Millis left = T + kHour + kSecond;
    TEST_ASSERT_TRUE(k.next(left, true, false, false) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(left + 4 * kSecond, true, false, false) == Do::nothing);  // back in a moment? still there
    TEST_ASSERT_TRUE(k.next(left + 6 * kSecond, true, false, false) == Do::close);
}

void test_kept_until_the_work_is_done() {
    LinkKeeper k;
    TEST_ASSERT_TRUE(k.next(T, false, true, false) == Do::open);  // at once
    for (Millis t = T; t < T + kMinute; t += kSecond) TEST_ASSERT_TRUE(k.next(t, true, true, false) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(T + kMinute + 6 * kSecond, true, false, false) == Do::close);
}

void test_three_tries_for_a_request_then_gives_up_once() {
    LinkKeeper k;
    Millis t = T;
    for (int i = 0; i < 3; i++) {
        TEST_ASSERT_TRUE(k.next(t, false, true, false) == Do::open);
        k.failed(t += 3 * kSecond);
        if (i < 2) {
            TEST_ASSERT_TRUE(k.next(t + 100, false, true, false) == Do::nothing);  // a breath between
            t += kSecond;
        }
    }
    TEST_ASSERT_TRUE(k.next(t, false, true, false) == Do::giveUp);
    TEST_ASSERT_TRUE(k.next(t + 100, false, false, false) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(t + kSecond, false, true, false) == Do::open);  // the next tap tries again
}

void test_watching_retries_slowly_but_a_tap_doesnt_wait() {
    LinkKeeper k;
    TEST_ASSERT_TRUE(k.next(T, false, false, true) == Do::open);
    k.failed(T + kSecond);
    TEST_ASSERT_TRUE(k.next(T + 14 * kSecond, false, false, true) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(T + 14 * kSecond, false, true, true) == Do::open);
    LinkKeeper q;
    q.next(T, false, false, true), q.failed(T);
    TEST_ASSERT_TRUE(q.next(T + 16 * kSecond, false, false, true) == Do::open);
}

// It broadcasts all the time, so one that isn't heard isn't there; and an attempt stops the hub listening for 5 s.
/// "fan release": the board is left to someone else (an update, a test from the Mac), then taken back.
void test_released_then_taken_back() {
    LinkKeeper k;
    TEST_ASSERT_TRUE(k.next(T, false, false, true) == Do::open);
    k.release(T + kSecond, 10 * kMinute);
    TEST_ASSERT_TRUE(k.released(T + kSecond));
    TEST_ASSERT_TRUE(k.next(T + kSecond, true, false, true) == Do::close);
    for (Millis t = T + 2 * kSecond; t < T + 10 * kMinute; t += kSecond) TEST_ASSERT_TRUE(k.next(t, false, false, true) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(T + 5 * kMinute, false, true, true) == Do::giveUp);  // a tap meanwhile is dropped, not kept
    TEST_ASSERT_FALSE(k.released(T + 11 * kMinute));
    TEST_ASSERT_TRUE(k.next(T + 11 * kMinute, false, false, true) == Do::open);
    k.release(T + kHour, 10 * kMinute), k.release(T + kHour, 0);  // or sooner
    TEST_ASSERT_TRUE(k.next(T + kHour, true, false, true) == Do::nothing);
}

void test_only_a_board_thats_heard() {
    LinkKeeper k;
    for (Millis t = T; t < T + kMinute; t += kSecond) TEST_ASSERT_TRUE(k.next(t, false, true, true, false) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(T + kMinute, false, false, true, true) == Do::open);
}

void test_a_dropped_connection_comes_back() {
    LinkKeeper k;
    k.next(T, false, true, true);
    TEST_ASSERT_TRUE(k.next(T + kSecond, true, true, true) == Do::nothing);
    TEST_ASSERT_TRUE(k.next(T + 2 * kSecond, false, true, true) == Do::open);
}

// Heard but not connectable: dropped with the usual words, and nothing moves later.
void test_a_request_that_cant_connect_is_dropped() {
    Saved s;
    s.fanTemp = 78, s.calibration = calibrated();
    Controller c(s);
    Millis now = T;
    auto heard = [&] { c.report({13.2, 0.01, false, 1, 0, false}, now); };
    heard();
    Request q;
    q.mode = Mode::manual;
    TEST_ASSERT_TRUE(c.request(q, now) == Answer::accepted);
    const Press p = c.next(now);
    TEST_ASSERT_TRUE(p.button == Button::power);
    c.notSent(p.number, now);
    TEST_ASSERT_TRUE(c.view(now).busy);
    c.cantConnect(now);
    TEST_ASSERT_FALSE(c.view(now).busy);
    TEST_ASSERT_EQUAL_STRING("fan not responding", c.view(now).note.c_str());
    TEST_ASSERT_TRUE(c.view(now).mode == Mode::off);
    for (int i = 0; i < 60; i++) {
        now += kSecond, heard();
        TEST_ASSERT_TRUE(c.next(now).button == Button::none);
    }
}

void test_saved_and_back() {
    Saved s;
    s.autoOn = true, s.running = true, s.lidOpen = true, s.airOut = false;
    s.speed = 7, s.lastSpeed = 6, s.wantedTemp = 71, s.fanTemp = 74, s.timerLeftS = 1234;
    s.lastNumber = 4000000001u, s.inFlight = Button::lid, s.boot = 0xFEDCBA98u;
    s.calibration = calibrated();
    const auto r = fromJson(toJson(s, 1766500000));
    TEST_ASSERT_TRUE(r.has_value());
    const Saved& b = r->saved;
    TEST_ASSERT_EQUAL_UINT32(1766500000, r->epoch);
    TEST_ASSERT_TRUE(b.autoOn && b.running && b.lidOpen && !b.airOut);
    TEST_ASSERT_TRUE(b.speed == 7 && b.lastSpeed == 6 && b.wantedTemp == 71 && b.fanTemp == 74 && b.timerLeftS == 1234);
    TEST_ASSERT_TRUE(b.lastNumber == 4000000001u && b.inFlight == Button::lid && b.boot == 0xFEDCBA98u);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, s.calibration.volts, b.calibration.volts);
    for (int i = 0; i <= 10; i++) TEST_ASSERT_DOUBLE_WITHIN(1e-3, s.calibration.amps[i], b.calibration.amps[i]);
}

void test_saved_unknowns_and_nonsense() {
    const auto fresh = fromJson(toJson(Saved{}, 0));
    TEST_ASSERT_TRUE(fresh && !fresh->saved.fanTemp && !fresh->saved.calibration.done() && fresh->saved.lastSpeed == 5);
    for (const char* bad : {"", "nonsense", "[]", "{\"v\":"}) TEST_ASSERT_FALSE(fromJson(bad).has_value());
    const auto part = fromJson("{\"lid\":true}");  // an older or shorter copy: the rest as new
    TEST_ASSERT_TRUE(part && part->saved.lidOpen && part->saved.airOut && part->saved.wantedTemp == 78);
}

void test_whats_written_and_when() {
    Saved a;
    a.calibration = calibrated();
    auto after = [&](auto change) { Saved b = a; change(b); return b; };
    // At once: a power cut would lose it for good.
    for (const Saved& b : {after([](Saved& s) { s.lidOpen = true; }), after([](Saved& s) { s.airOut = false; }),
                           after([](Saved& s) { s.running = true; }), after([](Saved& s) { s.autoOn = true; }),
                           after([](Saved& s) { s.boot = 9; }), after([](Saved& s) { s.inFlight = Button::lid; }),
                           after([](Saved& s) { s.inFlight = Button::power; })}) {
        TEST_ASSERT_TRUE(saveAtOnce(a, b));
        TEST_ASSERT_TRUE(worthSaving(a, b));
    }
    // Soon.
    for (const Saved& b : {after([](Saved& s) { s.speed = 3, s.lastNumber = 8, s.inFlight = Button::faster; }),
                           after([](Saved& s) { s.wantedTemp = 70; }), after([](Saved& s) { s.fanTemp = 70; }),
                           after([](Saved& s) { s.timerLeftS = 900; }), after([](Saved& s) { s.calibration.amps[4] += 1; })}) {
        TEST_ASSERT_FALSE(saveAtOnce(a, b));
        TEST_ASSERT_TRUE(worthSaving(a, b));
    }
    // Never: nothing, the timer counting down, Auto choosing its speed.
    TEST_ASSERT_FALSE(worthSaving(a, a));
    a.timerLeftS = 900;
    TEST_ASSERT_FALSE(worthSaving(a, after([](Saved& s) { s.timerLeftS = 400; })));
    a.autoOn = true;
    TEST_ASSERT_FALSE(worthSaving(a, after([](Saved& s) { s.speed = 7; })));
    TEST_ASSERT_TRUE(worthSaving(a, after([](Saved& s) { s.timerLeftS = 0; })));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_left_alone_when_nobody_needs_it);
    RUN_TEST(test_held_while_watching_then_let_go);
    RUN_TEST(test_kept_until_the_work_is_done);
    RUN_TEST(test_three_tries_for_a_request_then_gives_up_once);
    RUN_TEST(test_watching_retries_slowly_but_a_tap_doesnt_wait);
    RUN_TEST(test_a_dropped_connection_comes_back);
    RUN_TEST(test_released_then_taken_back);
    RUN_TEST(test_only_a_board_thats_heard);
    RUN_TEST(test_a_request_that_cant_connect_is_dropped);
    RUN_TEST(test_saved_and_back);
    RUN_TEST(test_saved_unknowns_and_nonsense);
    RUN_TEST(test_whats_written_and_when);
    return UNITY_END();
}
