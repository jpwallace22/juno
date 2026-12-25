// The hub and the fan's board, message by message (lib/fanlink). The bytes here are also checked by the Mac
// tool (scripts/protocol_test.go), so all three read them the same.
#include <unity.h>

#include <vector>

#include "fan.h"
#include "fanlink.h"

using namespace fanlink;

void setUp() {}
void tearDown() {}

const Report kReport = {13256, -1234, 0xA1B2C3D4, 258, true, false, true};
const uint8_t kOnAir[] = {0xFF, 0xFF, 'J',  'F',  1,    0xC8, 0x33, 0x2E, 0xFB,
                          0xD4, 0xC3, 0xB2, 0xA1, 0x02, 0x01, 0,    0,    0x05};

void test_broadcast_bytes() {
    const Broadcast b = broadcast(kReport);
    TEST_ASSERT_EQUAL(sizeof kOnAir, b.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kOnAir, b.data(), b.size());
    TEST_ASSERT_TRUE(readBroadcast(kOnAir, sizeof kOnAir) == kReport);
    for (int flags = 0; flags < 256; flags++) {
        Report r = kReport;
        r.autoLight = flags & 1, r.powerCut = flags & 2, r.sensor = flags & 4, r.wifi = flags & 8, r.trial = flags & 16,
        r.peak = uint8_t(flags >> 5);
        const Broadcast c = broadcast(r);
        TEST_ASSERT_TRUE(readBroadcast(c.data(), c.size()) == r);
    }
}

void test_other_broadcasts_are_not_ours() {
    TEST_ASSERT_FALSE(readBroadcast(kOnAir, sizeof kOnAir - 1).has_value());
    TEST_ASSERT_FALSE(readBroadcast(nullptr, 0).has_value());
    for (size_t i = 0; i < 5; i++) {  // company, "JF", version
        std::vector<uint8_t> d(kOnAir, kOnAir + sizeof kOnAir);
        d[i] ^= 1;
        TEST_ASSERT_FALSE(readBroadcast(d.data(), d.size()).has_value());
    }
}

/// The highest draw lately, coarsely, in what used to be spare: 0 is a board that doesn't say.
void test_peak() {
    TEST_ASSERT_EQUAL(1, peakStep(-400));
    TEST_ASSERT_EQUAL(1, peakStep(799));
    TEST_ASSERT_EQUAL(2, peakStep(800));
    TEST_ASSERT_EQUAL(7, peakStep(32767));
    TEST_ASSERT_FALSE(peakShunt(0).has_value());
    for (int s = 1; s <= 7; s++) TEST_ASSERT_EQUAL(s, peakStep(*peakShunt(uint8_t(s))));
}

// Seen 2026-12-23: for a moment after a restart the board broadcast a report it hadn't filled in yet, 0 V.
void test_an_empty_report_is_not_a_report() {
    const Broadcast b = broadcast(Report{});
    TEST_ASSERT_FALSE(readBroadcast(b.data(), b.size()).has_value());
    Tell t;
    t.report = Report{};
    const Bytes told = write(t);
    TEST_ASSERT_FALSE(readTell(told.d.data(), told.n).has_value());
}

void check(const Bytes& b, std::vector<uint8_t> want) {
    TEST_ASSERT_EQUAL(want.size(), b.n);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want.data(), b.d.data(), b.n);
}

void test_asks() {
    Ask hello;
    for (int i = 0; i < 16; i++) hello.secret[i] = uint8_t(i + 1);
    check(write(hello), {1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16});
    Ask press;
    press.kind = Ask::Kind::press, press.number = 0x01020304, press.button = 7;
    check(write(press), {2, 4, 3, 2, 1, 7});
    Ask timing;
    timing.kind = Ask::Kind::timing, timing.tap = 150, timing.power = 750, timing.hold = 3500, timing.gap = 300;
    check(write(timing), {3, 0x96, 0, 0xEE, 2, 0xAC, 0x0D, 0x2C, 1});
    Ask steps = timing;  // faster and slower with their own
    steps.gap = 100, steps.step = 100, steps.stepGap = 50;
    check(write(steps), {3, 0x96, 0, 0xEE, 2, 0xAC, 0x0D, 0x64, 0, 0x64, 0, 0x32, 0});
    Ask update;
    update.kind = Ask::Kind::update;
    check(write(update), {4});
    for (const Ask& a : {hello, press, timing, steps, update}) {
        const Bytes b = write(a);
        const auto back = readAsk(b.d.data(), b.n);
        TEST_ASSERT_TRUE(back.has_value() && back->kind == a.kind && back->secret == a.secret &&
                         back->number == a.number && back->button == a.button && back->tap == a.tap &&
                         back->power == a.power && back->hold == a.hold && back->gap == a.gap && back->step == a.step &&
                         back->stepGap == a.stepGap);
        TEST_ASSERT_FALSE(readAsk(b.d.data(), b.n - 1).has_value());  // cut short
        TEST_ASSERT_FALSE(readAsk(b.d.data(), b.n + 1).has_value());  // or more than it should be
    }
    const uint8_t unknown[] = {9, 0, 0};
    TEST_ASSERT_FALSE(readAsk(unknown, 3).has_value());
    TEST_ASSERT_FALSE(readAsk(nullptr, 0).has_value());
}

void test_tells() {
    Tell t;
    t.report = kReport;
    const Bytes b = write(t);
    TEST_ASSERT_EQUAL(1 + 13, b.n);  // the kind, then the report as broadcast
    TEST_ASSERT_EQUAL(1, b.d[0]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kOnAir + 5, b.d.data() + 1, 13);
    TEST_ASSERT_TRUE(readTell(b.d.data(), b.n)->report == kReport);
    for (int r = 0; r <= 6; r++) {
        Tell a;
        a.result = Result(r), a.number = 0x0A0B0C0D;
        const Bytes c = write(a);
        check(c, {2, uint8_t(r), 0x0D, 0x0C, 0x0B, 0x0A});
        const auto back = readTell(c.d.data(), c.n);
        TEST_ASSERT_TRUE(back && !back->report && back->result == a.result && back->number == a.number);
        TEST_ASSERT_FALSE(readTell(c.d.data(), c.n - 1).has_value());
    }
    const uint8_t odd[] = {2, 99, 0, 0, 0, 0};
    TEST_ASSERT_FALSE(readTell(odd, sizeof odd).has_value());
}

void test_notes() {
    Tell t;
    t.note = Note{Note::What::updateFailed, -2, 0x01020304};
    const Bytes b = write(t);
    check(b, {3, 7, 0xFE, 0xFF, 0xFF, 0xFF, 0x04, 0x03, 0x02, 0x01});
    const auto back = readTell(b.d.data(), b.n);
    TEST_ASSERT_TRUE(back && back->note && !back->report);
    TEST_ASSERT_TRUE(back->note->what == Note::What::updateFailed);
    TEST_ASSERT_EQUAL(-2, back->note->value);
    TEST_ASSERT_EQUAL(0x01020304, back->note->agoS);
    TEST_ASSERT_FALSE(readTell(b.d.data(), b.n - 1).has_value());

    const auto started = [](Restart r) { return Note{Note::What::started, int32_t(r)}; };
    TEST_ASSERT_EQUAL_STRING("started, reset: watchdog", text(started(Restart::watchdog)).c_str());
    TEST_ASSERT_EQUAL_STRING("started, reset: other", text(started(Restart::other)).c_str());
    TEST_ASSERT_FALSE(warns(started(Restart::powerOn)));
    TEST_ASSERT_FALSE(warns(started(Restart::software)));  // after an update
    TEST_ASSERT_TRUE(warns(started(Restart::crash)));
    TEST_ASSERT_TRUE(warns(started(Restart::other)));
    TEST_ASSERT_FALSE(warns({Note::What::sensorBack}));
    TEST_ASSERT_EQUAL_STRING("note 42 (7)", text({Note::What(42), 7}).c_str());  // a newer board's still gets logged
}

void test_secret() {
    const auto s = secretFrom("000102030405060708090a0b0C0D0E0F");
    TEST_ASSERT_TRUE(s.has_value());
    for (int i = 0; i < 16; i++) TEST_ASSERT_EQUAL(i, (*s)[i]);
    for (const char* bad : {"", "00", "000102030405060708090a0b0c0d0e0", "000102030405060708090a0b0c0d0e0f0",
                            "g00102030405060708090a0b0c0d0e0f"})
        TEST_ASSERT_FALSE(secretFrom(bad).has_value());
}

void test_buttons_are_numbered_as_the_hub_does() {
    using hub::fan::Button;
    const Button order[] = {Button::none,      Button::power,     Button::faster, Button::slower,
                            Button::direction, Button::automatic, Button::hold,   Button::lid};
    for (int i = 0; i <= kButtons; i++) TEST_ASSERT_EQUAL(i, int(order[i]));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_broadcast_bytes);
    RUN_TEST(test_peak);
    RUN_TEST(test_other_broadcasts_are_not_ours);
    RUN_TEST(test_an_empty_report_is_not_a_report);
    RUN_TEST(test_asks);
    RUN_TEST(test_tells);
    RUN_TEST(test_notes);
    RUN_TEST(test_secret);
    RUN_TEST(test_buttons_are_numbered_as_the_hub_does);
    return UNITY_END();
}
