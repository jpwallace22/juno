// The Level page's block plan: the stacks that bring the van closest to level, head up if not.
#include <ArduinoJson.h>
#include <unity.h>

#include <fstream>

#include "leveling.h"
#include "leveling_session.h"
#include "link_session.h"
#include "../signed_in.h"

using namespace hub;

void setUp() {}
void tearDown() {}

void test_blocks_in_a_pyramid() {
    TEST_ASSERT_EQUAL(0, blocksFor(0));
    TEST_ASSERT_EQUAL(1, blocksFor(1));
    TEST_ASSERT_EQUAL(3, blocksFor(2));  // 2 on the ground, 1 on top
    TEST_ASSERT_EQUAL(4, blocksFor(3));  // 2 on the ground, 2 stacked on top
    TEST_ASSERT_EQUAL(5, blocksFor(4));
}

void test_level_needs_nothing() {
    const LevelPlan p = planLevel({0.03, -0.04});
    for (int t = 0; t < kTires; t++) TEST_ASSERT_EQUAL(0, p.layers[t]);
    TEST_ASSERT_EQUAL(0, p.blocks);
}

// Head up 0.9°, rear up 0.3°: the passenger side up, with the driver front too so the diagonals stay
// even (all four tires loaded): driver front 1, passenger front 2, passenger rear 1.
void test_head_up_and_rear_up() {
    const LevelPlan p = planLevel({0.9, 0.3});
    TEST_ASSERT_EQUAL(1, p.layers[driverFront]);
    TEST_ASSERT_EQUAL(0, p.layers[driverRear]);
    TEST_ASSERT_EQUAL(2, p.layers[passengerFront]);
    TEST_ASSERT_EQUAL(1, p.layers[passengerRear]);
    TEST_ASSERT_EQUAL(5, p.blocks);
    TEST_ASSERT_EQUAL_DOUBLE(0.9, p.headUp);
}

// Every plan keeps the diagonals within an inch, so the frame doesn't twist.
void test_no_twist() {
    for (double h = -3; h <= 3; h += 0.5)
        for (double r = -1.5; r <= 1.5; r += 0.5) {
            const LevelPlan p = planLevel({h, r});
            const int twist =
                (p.layers[driverFront] + p.layers[passengerRear]) - (p.layers[driverRear] + p.layers[passengerFront]);
            TEST_ASSERT_TRUE(twist >= -1 && twist <= 1);
        }
}

// Head down: the driver side goes up, and when whole blocks can't make it level it ends head up.
void test_head_down_ends_head_up() {
    const LevelPlan p = planLevel({-0.6, 0});
    TEST_ASSERT_EQUAL(p.layers[driverFront], p.layers[driverRear]);
    TEST_ASSERT_TRUE(p.layers[driverFront] >= 1);
    TEST_ASSERT_EQUAL(0, p.layers[passengerFront] + p.layers[passengerRear]);
    // 1 in across 72 in is 0.8°: from -0.6° that's +0.2°, head up (not -0.6 left as it was).
    TEST_ASSERT_EQUAL(1, p.layers[driverFront]);
}

// Never higher than 6 a tire: a steep lean gets the most the stacks can do.
void test_stacks_stop_at_six() {
    const LevelPlan p = planLevel({9.0, 0});
    for (int t = 0; t < kTires; t++) TEST_ASSERT_TRUE(p.layers[t] <= 6);
    TEST_ASSERT_EQUAL(6, p.layers[passengerFront]);
    TEST_ASSERT_EQUAL(6, p.layers[passengerRear]);
    TEST_ASSERT_EQUAL(7, blocksFor(6));
}

// Off the user's blocks on flat ground (2026-12-20). Their blocks: left (driver) front ~1.75, right front
// ~5.5, right rear 5. The hub read 3.40° / 0.90° from its level; undoing the sensor's 7.1° turn that's
// 3.49° / 0.47°, as their blocks predict. Plan: their setup in whole blocks (rounded so the head stays up).
void test_off_the_blocks() {
    const Lean van = vanLean({3.40, 0.90});
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 3.49, van.x);
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.47, van.z);
    const LevelPlan p = planLevel(van);
    TEST_ASSERT_EQUAL(1, p.layers[driverFront]);
    TEST_ASSERT_EQUAL(0, p.layers[driverRear]);
    TEST_ASSERT_EQUAL(5, p.layers[passengerFront]);
    TEST_ASSERT_EQUAL(4, p.layers[passengerRear]);
}

// The page's words: from the hub's level, in the van's terms (x: head up, z: rear up).
void test_level_page() {
    VanShape straight;
    straight.sensorTurnDeg = 0;  // the words, not the sensor's turn
    const LevelPage none = makeLevelPage(std::nullopt, Tilt{0, -1, 0}, straight);
    TEST_ASSERT_FALSE(none.known);
    TEST_ASSERT_EQUAL_STRING("–", none.headWord.c_str());

    const Tilt level{0.023, -0.992, 0.152};
    // A sensor reading all zeros (reset, asleep) is no reading: never angles like 178.8°.
    const LevelPage zeros = makeLevelPage(Tilt{0, 0.0001, 0.0002}, level, straight);
    TEST_ASSERT_FALSE(zeros.known);
    TEST_ASSERT_EQUAL_STRING("–", zeros.headWord.c_str());  // no reading: the saved level is still there
    TEST_ASSERT_EQUAL_STRING("–", makeLevelPage(std::nullopt, level, straight).endsWord.c_str());
    TEST_ASSERT_EQUAL_STRING("Not set", makeLevelPage(level, std::nullopt, straight).headWord.c_str());
    const LevelPage same = makeLevelPage(level, level, straight);
    TEST_ASSERT_TRUE(same.known && same.headLevel && same.endsLevel);
    TEST_ASSERT_EQUAL_STRING("Level", same.headWord.c_str());
    TEST_ASSERT_EQUAL_STRING("", same.headValue.c_str());  // "Level", no number

    // Under 0.2° is level, with no number (0.0017 g ≈ 0.1°)...
    const LevelPage tenth = makeLevelPage(Tilt{0.023 + 0.0017, -0.992, 0.152 - 0.0033}, level, straight);
    TEST_ASSERT_EQUAL_STRING("Level", tenth.headWord.c_str());
    TEST_ASSERT_EQUAL_STRING("", tenth.headValue.c_str());
    TEST_ASSERT_EQUAL_STRING("Level", tenth.endsWord.c_str());
    TEST_ASSERT_EQUAL(0, tenth.plan.blocks);
    // ...from 0.2° it's a direction and its degrees.
    const LevelPage some = makeLevelPage(Tilt{0.023 + 0.0052, -0.992, 0.152 - 0.0052}, level, straight);
    TEST_ASSERT_EQUAL_STRING("Head up", some.headWord.c_str());
    TEST_ASSERT_EQUAL_STRING("0.3°", some.headValue.c_str());
    TEST_ASSERT_EQUAL_STRING("Nose up", some.endsWord.c_str());
    TEST_ASSERT_EQUAL_STRING("0.3°", some.endsValue.c_str());

    // About 0.9° head up (x) and 0.3° rear up (z).
    const LevelPage p = makeLevelPage(Tilt{0.023 + 0.0157, -0.992, 0.152 + 0.0052}, level, straight);
    TEST_ASSERT_EQUAL_STRING("Head up", p.headWord.c_str());
    TEST_ASSERT_EQUAL_STRING("0.9°", p.headValue.c_str());
    TEST_ASSERT_EQUAL_STRING("Nose down", p.endsWord.c_str());
    TEST_ASSERT_EQUAL_STRING("0.3°", p.endsValue.c_str());
    TEST_ASSERT_EQUAL(5, p.plan.blocks);
}

// Levelling: the page follows within a few seconds. Level: getting into bed doesn't undo it, a block does.
void test_steady_tilt() {
    const Tilt level{0.023, -0.992, 0.152};
    const double perDeg = 0.992 * 3.14159265 / 180;  // g per degree along x or z, upright
    auto tilted = [&](double head, double rear) {
        return Tilt{level.x + head * perDeg, level.y, level.z + rear * perDeg};
    };
    auto lean = [&](const SteadyTilt& st) { return leanFrom(level, *st.shown()); };

    SteadyTilt st;
    for (int i = 0; i < 3; i++) st.add(tilted(0.9, 0.3), false);  // needs blocks: no hold
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.9, lean(st).x);
    for (int i = 0; i < 3; i++) st.add(tilted(0.5, 0.1), false);  // a block went in
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.5, lean(st).x);

    for (int i = 0; i < 5; i++) st.add(tilted(0, 0), true);          // level now: held from here
    for (int i = 0; i < 20; i++) st.add(tilted(0.21, -0.33), true);  // 220 lb, soft springs, seat to bed
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0, lean(st).x);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0, lean(st).z);
    for (int i = 0; i < 20; i++) st.add(tilted(0, 0), true);     // back to the seat
    for (int i = 0; i < 6; i++) st.add(tilted(0, -0.42), true);  // a pair of blocks under the rear tires
    TEST_ASSERT_DOUBLE_WITHIN(0.01, -0.42, lean(st).z);
    for (int i = 0; i < 6; i++) st.add(tilted(0.4, -0.42 + 0.21), true);  // and one under a front tire
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.4, lean(st).x);
}

// ---- Leveling on the phone. The examples (fixtures/leveling.json) are the same JunoKit's tests read.

static JsonDocument examples() {
    JsonDocument d;
    std::ifstream f(LEVELING_PATH);
    TEST_ASSERT_FALSE(bool(deserializeJson(d, f)));
    return d;
}
static void same(JsonVariantConst want, const std::string& got) {
    JsonDocument d;
    TEST_ASSERT_FALSE(bool(deserializeJson(d, got)));
    TEST_ASSERT_TRUE_MESSAGE(want == d.as<JsonVariantConst>(), got.c_str());
}

void test_leveling_messages() {
    const JsonDocument ex = examples();
    const Tilt level{0.023, -0.992, 0.152};
    LevelPage p;
    p.known = true, p.headWord = "Head up", p.headValue = "0.9°", p.endsWord = "Nose down", p.endsValue = "0.3°";
    p.plan.layers[driverFront] = 1, p.plan.layers[passengerFront] = 2, p.plan.layers[passengerRear] = 1;
    same(ex["messages"]["blocks"], levelingMessage("3fa9c1d2", p, 5));
    same(ex["messages"]["level"], levelingMessage("3fa9c1d2", makeLevelPage(level, level), 5));
    same(ex["messages"]["notSet"], levelingMessage("3fa9c1d2", makeLevelPage(level, std::nullopt), 5));
    same(ex["messages"]["over"], levelingOver("3fa9c1d2", "stopped"));
}

void test_leveling_requests() {
    const JsonDocument ex = examples();
    const std::string hello = R"({"t":"hello","n":"00","client":"phone"})";
    App app;
    const auto say = [&](LinkSession& s, const char* which) {
        std::string json;
        serializeJson(ex["requests"][which], json);
        return s.onMessage(app.sealed(json)).leveling;
    };
    LinkSession s(kKey);
    TEST_ASSERT_TRUE(say(s, "start").ask == LinkSession::Leveling::none);  // not before hello
    TEST_ASSERT_FALSE(s.leveling());
    signIn(s, app, hello);
    auto r = say(s, "start");
    TEST_ASSERT_TRUE(r.ask == LinkSession::Leveling::start && r.id == "3fa9c1d2" && s.leveling());
    r = say(s, "stop");
    TEST_ASSERT_TRUE(r.ask == LinkSession::Leveling::stop && r.id == "3fa9c1d2" && !s.leveling());
    r = say(s, "resume");
    TEST_ASSERT_TRUE(r.ask == LinkSession::Leveling::resume && s.leveling());
    app = App();
    signIn(s, app, hello, 'b');  // Juno started again: it will say
    TEST_ASSERT_FALSE(s.leveling());
    TEST_ASSERT_TRUE(say(s, "off").id.empty());
    TEST_ASSERT_TRUE(s.onMessage(app.sealed(R"({"t":"leveling","on":true})")).leveling.ask ==
                     LinkSession::Leveling::none);  // no id
}

void test_leveling_ends_by_itself() {
    LevelingSession s;
    TEST_ASSERT_FALSE(s.on() || s.update(kLevelingAtMost));
    s.start("a", 10 * kSecond);
    TEST_ASSERT_FALSE(s.update(10 * kSecond + kLevelingAtMost - 1));
    TEST_ASSERT_TRUE(s.update(10 * kSecond + kLevelingAtMost));
    TEST_ASSERT_FALSE(s.on() || s.update(2 * kLevelingAtMost));  // said once
    TEST_ASSERT_EQUAL_STRING("time", s.why("a"));
}

void test_leveling_ends_once_level() {
    LevelingSession s;
    s.start("a", 0);
    TEST_ASSERT_FALSE(s.update(kSecond, true) || s.update(kLevelFor, true));
    TEST_ASSERT_FALSE(s.update(kLevelFor + kSecond / 2, false));  // off a block again: from the start
    TEST_ASSERT_FALSE(s.update(kLevelFor + kSecond, true) || s.update(2 * kLevelFor, true));
    TEST_ASSERT_FALSE(s.update(5 * kLevelFor));  // the sensor has gone quiet: its last word doesn't count
    TEST_ASSERT_TRUE(s.update(5 * kLevelFor + 1, true));
    TEST_ASSERT_EQUAL_STRING("level", s.why("a"));
    s.start("b", 6 * kLevelFor);
    TEST_ASSERT_FALSE(s.update(6 * kLevelFor + kSecond, true));  // the one before doesn't count
}

void test_leveling_on_the_hubs_screen() {
    LevelingScreen s;
    TEST_ASSERT_FALSE(s.over());
    s.started(false);
    TEST_ASSERT_TRUE(s.over());
    TEST_ASSERT_FALSE(s.over());
    s.started(false), s.moved();  // someone went to another page, or it went dark
    TEST_ASSERT_FALSE(s.over());
    s.started(true);  // it was open already
    TEST_ASSERT_FALSE(s.over());
}

// Picking up after a lost connection never starts leveling: not one that's over, nor one from before a restart.
void test_leveling_resume() {
    LevelingSession s;
    TEST_ASSERT_FALSE(s.resume("a"));
    TEST_ASSERT_EQUAL_STRING("unknown", s.why("a"));
    s.start("a", 0);
    TEST_ASSERT_TRUE(s.resume("a"));
    TEST_ASSERT_TRUE(s.stop("a"));
    TEST_ASSERT_FALSE(s.resume("a") || s.on());
    TEST_ASSERT_EQUAL_STRING("stopped", s.why("a"));
}

// Stop, then Level at once: the old one's stop, said again late, doesn't end the new one.
void test_leveling_late_stop() {
    LevelingSession s;
    s.start("a", 0), s.start("b", kSecond);
    TEST_ASSERT_FALSE(s.stop("a"));
    TEST_ASSERT_TRUE(s.on() && s.id() == "b");
    TEST_ASSERT_TRUE(s.stop(""));  // no id, from a phone that isn't leveling: whichever is on
    TEST_ASSERT_FALSE(s.on() || s.stop(""));
}

void test_leveling_summary() {
    LevelingSession s;
    s.start("a", 0);
    s.sent(kSecond);
    TEST_ASSERT_EQUAL(4 * kSecond, s.sent(5 * kSecond));
    s.sent(6 * kSecond);
    TEST_ASSERT_EQUAL_STRING("after 2 min, 3 readings, at most 4.0 s apart", s.summary(2 * kMinute).c_str());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_leveling_messages);
    RUN_TEST(test_leveling_requests);
    RUN_TEST(test_leveling_ends_by_itself);
    RUN_TEST(test_leveling_ends_once_level);
    RUN_TEST(test_leveling_on_the_hubs_screen);
    RUN_TEST(test_leveling_resume);
    RUN_TEST(test_leveling_late_stop);
    RUN_TEST(test_leveling_summary);
    RUN_TEST(test_blocks_in_a_pyramid);
    RUN_TEST(test_level_needs_nothing);
    RUN_TEST(test_head_up_and_rear_up);
    RUN_TEST(test_no_twist);
    RUN_TEST(test_head_down_ends_head_up);
    RUN_TEST(test_stacks_stop_at_six);
    RUN_TEST(test_off_the_blocks);
    RUN_TEST(test_level_page);
    RUN_TEST(test_steady_tilt);
    return UNITY_END();
}
