// What a reading means: the one set of rules every screen and the notifications use.
#include <unity.h>

#include "readings.h"
#include "van_state.h"
#include "sample.h"

#include <vector>

using namespace hub;
using namespace hub::readings;

void setUp() {}
void tearDown() {}

void test_battery_levels() {
    TEST_ASSERT_TRUE(batteryLevel(100) == Level::good);
    TEST_ASSERT_TRUE(batteryLevel(50) == Level::good);
    TEST_ASSERT_TRUE(batteryLevel(49) == Level::low);
    TEST_ASSERT_TRUE(batteryLevel(20) == Level::low);
    TEST_ASSERT_TRUE(batteryLevel(19) == Level::critical);
}

void test_propane_levels() {
    TEST_ASSERT_TRUE(airLevel(999) == Level::good);
    TEST_ASSERT_TRUE(airLevel(1000) == Level::low);
    TEST_ASSERT_TRUE(airLevel(1999) == Level::low);
    TEST_ASSERT_TRUE(airLevel(2000) == Level::critical);
    TEST_ASSERT_TRUE(propaneLevel(26) == Level::good);
    TEST_ASSERT_TRUE(propaneLevel(25) == Level::low);
    TEST_ASSERT_TRUE(propaneLevel(11) == Level::low);
    TEST_ASSERT_TRUE(propaneLevel(10) == Level::critical);
}

static juno::redodo::Reading battery(int soc, double amps, double remainingAh, int capacityAh = 280) {
    juno::redodo::Reading r;
    r.socPercent = soc, r.amps = amps, r.remainingAh = remainingAh, r.capacityAh = capacityAh;
    return r;
}

void test_battery_eta() {
    BatteryEta e = batteryEta(battery(78, -4.0, 218.4));
    TEST_ASSERT_TRUE(e.kind == BatteryEta::Kind::toEmpty);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 54.6, e.hours);
    e = batteryEta(battery(50, 14.0, 140));
    TEST_ASSERT_TRUE(e.kind == BatteryEta::Kind::toFull);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 10.0, e.hours);
    TEST_ASSERT_TRUE(batteryEta(battery(100, 2.0, 280)).kind == BatteryEta::Kind::full);
    TEST_ASSERT_TRUE(batteryEta(battery(100, 0.1, 280)).kind == BatteryEta::Kind::full);
    TEST_ASSERT_TRUE(batteryEta(battery(70, 0.2, 196)).kind == BatteryEta::Kind::steady);
    TEST_ASSERT_TRUE(batteryEta(battery(70, -0.29, 196)).kind == BatteryEta::Kind::steady);
    // Remaining over capacity (a full battery reads a little high): time to empty uses capacity.
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 28.6, batteryEta(battery(100, -10.0, 290, 286)).hours);
}

void test_fridge_states() {
    TEST_ASSERT_TRUE(fridgeState(40.0) == FridgeState::cold);
    TEST_ASSERT_TRUE(fridgeState(40.1) == FridgeState::warm);
    TEST_ASSERT_TRUE(fridgeState(33.0) == FridgeState::cold);
    TEST_ASSERT_TRUE(fridgeState(32.9) == FridgeState::freezing);
}

void test_fresh_follows_the_schedule() {
    const Millis now = 100 * kMinute;
    // The battery and heater: 5 min, watching or not.
    for (Device d : {Device::battery, Device::heater})
        for (bool watching : {true, false}) {
            TEST_ASSERT_TRUE(fresh(d, now - 5 * kMinute, now, watching));
            TEST_ASSERT_FALSE(fresh(d, now - 5 * kMinute - kSecond, now, watching));
        }
    // The dish is read every 5 s while watching, so 20 s old is a missed read; every minute idle.
    TEST_ASSERT_FALSE(fresh(Device::dish, now - 20 * kSecond, now, true));
    TEST_ASSERT_TRUE(fresh(Device::dish, now - 20 * kSecond, now, false));
    // Never heard, or a time in the future: not fresh.
    TEST_ASSERT_FALSE(fresh(Device::fridge, 0, now, false));
    TEST_ASSERT_FALSE(fresh(Device::fridge, now + kSecond, now, false));
    TEST_ASSERT_TRUE(fresh(Device::fridge, now - 2 * kMinute, now, false));
}

void test_fridge_extremes_over_24_hours() {
    // Newest first: minute 3000 down to 1000, the fridge between 36 and 44 °F.
    std::vector<Sample> h;
    for (uint32_t m = 3000; m >= 1000; m--) {
        Sample s{};
        s.upMin = m;
        s.fridgeDeciF = int16_t(400 + (m % 40) * 2 - 40);  // 36.0 … 43.8 °F
        if (m == 2500) s.fridgeDeciF = 330;                  // a cold spike, 500 min ago
        if (m == 1500) s.fridgeDeciF = 500;                  // a warm spike, but 25 h ago: outside
        if (m == 2999) s.fridgeDeciF = kUnknown;             // a gap: skipped
        h.push_back(s);
    }
    auto at = [&](size_t i, Sample& out) { return i < h.size() ? (out = h[i], true) : false; };
    const FridgeExtremes e = fridgeExtremes(at, h.size(), 3000);
    TEST_ASSERT_EQUAL(330, e.low.deciF);
    TEST_ASSERT_EQUAL(2500, e.low.upMin);
    TEST_ASSERT_EQUAL(438, e.high.deciF);  // the 50 °F spike is older than 24 h
    TEST_ASSERT_FALSE(fridgeExtremes(at, 0, 3000).low.known());
}

// Warnings: a fault the device reports, worded once for every screen; none for a healthy device.
void test_warnings() {
    juno::redodo::Reading b;
    TEST_ASSERT_EQUAL_STRING("", batteryWarning(b).c_str());
    b.faultFlags = 4;
    TEST_ASSERT_EQUAL_STRING("BMS fault 0x00000004", batteryWarning(b).c_str());
    juno::victron::Solar s;
    TEST_ASSERT_EQUAL_STRING("", solarWarning(s).c_str());
    s.error = 0;
    TEST_ASSERT_EQUAL_STRING("", solarWarning(s).c_str());
    s.error = 2;
    TEST_ASSERT_EQUAL_STRING("Charger error 2: Battery voltage too high", solarWarning(s).c_str());
    juno::velit::Status h;
    TEST_ASSERT_EQUAL_STRING("", heaterWarning(h).c_str());
    h.fault = 14;
    TEST_ASSERT_EQUAL_STRING("Fault 14: CO exceeded", heaterWarning(h).c_str());
    h.fault = 99;
    TEST_ASSERT_EQUAL_STRING("Fault 99", heaterWarning(h).c_str());
    juno::starlink::Summary d;
    d.alert = "Update pending";
    TEST_ASSERT_EQUAL_STRING("Update pending", dishWarning(d).c_str());
}

// The lean from "tilt zero": degrees along each board axis, relative to the saved level. The hub's
// reading on 2026-12-20 (board upright, Y down) as the level; half a degree is ~0.0087 g.
void test_lean_from_level() {
    const hub::Tilt level{0.023, -0.992, 0.152};
    hub::Lean l = hub::leanFrom(level, level);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0, l.x);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0, l.z);
    l = hub::leanFrom(level, {0.023 + 0.0087, -0.992, 0.152});
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.5, l.x);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0, l.z);
    l = hub::leanFrom(level, {0.023, -0.992, 0.152 - 0.0087});
    TEST_ASSERT_DOUBLE_WITHIN(0.02, -0.5, l.z);
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0, l.x);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_battery_levels);
    RUN_TEST(test_propane_levels);
    RUN_TEST(test_battery_eta);
    RUN_TEST(test_fridge_states);
    RUN_TEST(test_fresh_follows_the_schedule);
    RUN_TEST(test_fridge_extremes_over_24_hours);
    RUN_TEST(test_warnings);
    RUN_TEST(test_lean_from_level);
    return UNITY_END();
}
