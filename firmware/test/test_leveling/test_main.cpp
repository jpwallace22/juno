// The Level page's block plan: the stacks that bring the van closest to level, head up if not.
#include <unity.h>

#include "leveling.h"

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

int main(int, char**) {
    UNITY_BEGIN();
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
