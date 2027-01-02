// What a reading means: the one set of rules every screen and the notifications use.
#include <ArduinoJson.h>
#include <unity.h>

#include <fstream>
#include <sstream>

#include "readings.h"
#include "run_out.h"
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

/// Hours from Dec 31 2026, 2 PM in the van.
static std::optional<RunsOut> outIn(double hours, int to = 10, int64_t weatherAgeS = 0) {
    constexpr int64_t now = 1798754400;
    return runsOut({hub::RunOut::Kind::at, to, now + int64_t(hours * 3600)}, now, now - weatherAgeS);
}

void test_run_out_level() {
    TEST_ASSERT_TRUE(outIn(200)->level == Level::good);
    TEST_ASSERT_TRUE(outIn(72 + 1 / 60.0)->level == Level::good);
    TEST_ASSERT_TRUE(outIn(72)->level == Level::low);
    TEST_ASSERT_TRUE(outIn(24 + 1 / 60.0)->level == Level::low);
    TEST_ASSERT_TRUE(outIn(24)->level == Level::critical);
    TEST_ASSERT_TRUE_MESSAGE(outIn(-0.4)->level == Level::critical, "shown to the hour, so it can be just past");
    TEST_ASSERT_TRUE_MESSAGE(outIn(5, 0)->level == Level::critical, "the same hours when it counts to 0 %");
    TEST_ASSERT_EQUAL(0, outIn(5, 0)->to);
}

void test_run_out_words() {
    const char* tz = getenv("TZ");
    const std::string before = tz ? tz : "";
    setenv("TZ", "PST8", 1), tzset();
    TEST_ASSERT_EQUAL_STRING("Sun 3 AM", outIn(61)->text.c_str());
    TEST_ASSERT_EQUAL_STRING("Fri 12 AM", outIn(10)->text.c_str());
    TEST_ASSERT_EQUAL_STRING("Fri 12 PM", outIn(22)->text.c_str());
    TEST_ASSERT_EQUAL_STRING("Wed 1 PM", outIn(6 * 24 - 1)->text.c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Jan 6", outIn(6 * 24)->text.c_str(), "from 6 days on, the date alone");
    before.empty() ? unsetenv("TZ") : setenv("TZ", before.c_str(), 1);
    tzset();
}

void test_run_out_never_and_unknown() {
    constexpr int64_t now = 1798754400;
    TEST_ASSERT_FALSE(runsOut({}, now, now).has_value());
    const auto never = runsOut({hub::RunOut::Kind::never, 10, 0}, now, now);
    TEST_ASSERT_TRUE(never && never->never && never->level == Level::good && never->text.empty());
    TEST_ASSERT_EQUAL_MESSAGE(0, outIn(50, 10, 86399)->forecastAgeS, "said only once it's a day old");
    TEST_ASSERT_EQUAL(86400, outIn(50, 10, 86400)->forecastAgeS);
}

void test_fridge_states() {
    TEST_ASSERT_TRUE(fridgeState(40.0) == FridgeState::cold);
    TEST_ASSERT_TRUE(fridgeState(40.1) == FridgeState::warm);
    TEST_ASSERT_TRUE(fridgeState(33.0) == FridgeState::cold);
    TEST_ASSERT_TRUE(fridgeState(32.9) == FridgeState::freezing);
}

void test_fresh_follows_the_schedule() {
    const Millis now = 100 * kMinute;
    // The battery and heater: read every 5 min idle.
    for (Device d : {Device::battery, Device::heater}) {
        TEST_ASSERT_TRUE(fresh(d, now - 5 * kMinute, now));
        TEST_ASSERT_FALSE(fresh(d, now - 5 * kMinute - kSecond, now));
    }
    // The dish: every minute idle.
    TEST_ASSERT_TRUE(fresh(Device::dish, now - 130 * kSecond, now));
    TEST_ASSERT_FALSE(fresh(Device::dish, now - 131 * kSecond, now));
    // Never heard, or a time in the future: not fresh.
    TEST_ASSERT_FALSE(fresh(Device::fridge, 0, now));
    TEST_ASSERT_FALSE(fresh(Device::fridge, now + kSecond, now));
    TEST_ASSERT_TRUE(fresh(Device::fridge, now - 2 * kMinute, now));
}

DaySpan span(int32_t from) {
    DaySpan d;
    d.from = from, d.minutes = 24 * 60;
    return d;
}

void test_fridge_extremes_today() {
    // Newest first: minute 3000 down to 1000, the fridge between 36 and 44 °F.
    std::vector<Sample> h;
    for (int32_t m = 3000; m >= 1000; m--) {
        Sample s{};
        s.upMin = m;
        s.fridgeDeciF = int16_t(400 + (m % 40) * 2 - 40);  // 36.0 … 43.8 °F
        if (m == 2500) s.fridgeDeciF = 330;                // a cold spike today
        if (m == 1999) s.fridgeDeciF = 500;                // a warm spike a minute before midnight
        if (m == 2999) s.fridgeDeciF = kUnknown;           // a gap: skipped
        h.push_back(s);
    }
    auto at = [&](size_t i, Sample& out) { return i < h.size() ? (out = h[i], true) : false; };
    const FridgeExtremes e = fridgeExtremes(at, h.size(), span(2000));
    TEST_ASSERT_EQUAL(330, e.low.deciF);
    TEST_ASSERT_EQUAL(2500, e.low.upMin);
    TEST_ASSERT_EQUAL(438, e.high.deciF);
    TEST_ASSERT_FALSE(fridgeExtremes(at, 0, span(2000)).low.known());
    TEST_ASSERT_FALSE(fridgeExtremes(at, h.size(), DaySpan{}).low.known());
}

void test_today_is_midnight_to_midnight() {
    setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1), tzset();
    // 2026-12-28 21:30:20 in California, up 100 minutes and 5 seconds.
    DaySpan d = today(1798522220, 6005);
    TEST_ASSERT_EQUAL_INT64(1798444800, d.startsAt);
    TEST_ASSERT_EQUAL_INT64(1798531200, d.endsAt);
    TEST_ASSERT_EQUAL(1440, d.minutes);
    TEST_ASSERT_EQUAL(100 - (21 * 60 + 30), d.from);  // before this boot
    TEST_ASSERT_TRUE(d.has(100) && d.has(d.from) && !d.has(d.from - 1));
    // A minute after midnight, up since long before it.
    d = today(1798531260, 600030);
    TEST_ASSERT_EQUAL_INT64(1798531200, d.startsAt);
    TEST_ASSERT_EQUAL(10000, d.from);
    TEST_ASSERT_TRUE(!d.has(9999) && d.has(10000));
    // The days the clocks change: 23 and 25 hours.
    TEST_ASSERT_EQUAL(23 * 60, today(1772996400, 60).minutes);
    TEST_ASSERT_EQUAL(25 * 60, today(1793563200, 60).minutes);
    // 5 AM by the clock on the wall, also when it isn't five hours after midnight.
    for (auto [now, hours] : {std::pair{1798522220, 5}, {1772996400, 4}, {1793563200, 6}})
        TEST_ASSERT_EQUAL(hours * 60, today(now, 600000).fiveAm - today(now, 600000).from);
}

// The charger's count for a day (Wh ÷ 10), as `steps` of (minutes after midnight, count); before midnight is negative.
std::optional<int> solarOf(std::vector<std::pair<int, int>> steps) {
    std::vector<Sample> h;
    for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
        Sample s{};
        s.upMin = 5000 + it->first, s.solarYieldDaWh = int16_t(it->second);
        h.push_back(s);
    }
    return solarIn([&](size_t i, Sample& out) { return i < h.size() ? (out = h[i], true) : false; }, h.size(),
                   span(5000));
}

void test_solar_total_is_the_days() {
    // As on 2026-12-28: 0 since the evening before, 370 Wh by the last sun, and the charger starts again at 21:14.
    TEST_ASSERT_EQUAL(370, *solarOf({{-60, 0}, {0, 0}, {600, 12}, {1004, 37}, {1273, 37}, {1274, 0}, {1439, 0}}));
    // In summer it starts again after midnight: yesterday's count isn't today's.
    TEST_ASSERT_EQUAL(0, *solarOf({{-1, 90}, {0, 90}, {20, 90}}));
    TEST_ASSERT_EQUAL(50, *solarOf({{-1, 90}, {0, 90}, {30, 0}, {600, 5}}));
    // It wavers by a step, which isn't a new start.
    TEST_ASSERT_EQUAL(730, *solarOf({{-1, 0}, {600, 72}, {601, 71}, {602, 72}, {603, 73}}));
    // The hub was off overnight, or has nothing from before: the charger's count is today's.
    TEST_ASSERT_EQUAL(600, *solarOf({{-300, 50}, {780, 60}}));
    TEST_ASSERT_EQUAL(400, *solarOf({{720, 40}}));
    // Off for a while in the day.
    TEST_ASSERT_EQUAL(500, *solarOf({{-1, 0}, {600, 20}, {800, 50}}));
    TEST_ASSERT_EQUAL(500, *solarOf({{-1, 0}, {500, 20}, {1000, 50}}));  // most of it
    TEST_ASSERT_FALSE(solarOf({{-1, 90}}).has_value());                  // nothing yet today
}

// Three days in a row, the same ones the server's tests take from 3 AM to 3 AM (fixtures/solar-days.json).
void test_solar_totals_agree_with_the_servers() {
    std::ifstream f("test/fixtures/solar-days.json");
    std::stringstream all;
    all << f.rdbuf();
    JsonDocument d;
    TEST_ASSERT_FALSE(deserializeJson(d, all.str()));
    TEST_ASSERT_EQUAL(3, d["dayWh"].size());
    for (int day = 0; day < 3; day++) {
        std::vector<std::pair<int, int>> steps;
        for (JsonArrayConst r : d["rows"].as<JsonArrayConst>())
            if (const int m = r[0].as<int>() - day * 1440; m < 1440) steps.push_back({m, r[1].as<int>()});
        TEST_ASSERT_EQUAL(d["dayWh"][day].as<int>(), *solarOf(steps));
    }
}

Sample powers(int upMin, int solarW, int centiV, int deciA) {
    Sample s{};
    s.upMin = upMin, s.solarW = int16_t(solarW), s.batteryCentiV = int16_t(centiV), s.batteryDeciA = int16_t(deciA);
    return s;
}

void test_what_a_minute_used() {
    TEST_ASSERT_EQUAL(80, *usedW(powers(0, 212, 1320, 100)));   // 132 W of it into the battery
    TEST_ASSERT_EQUAL(69, *usedW(powers(0, 0, 1326, -52)));     // at night, from the battery
    TEST_ASSERT_EQUAL(212, *usedW(powers(0, 212, 1360, 0)));    // full
    TEST_ASSERT_EQUAL(-12, *usedW(powers(0, 120, 1320, 100)));  // read a moment apart: kept
    TEST_ASSERT_FALSE(usedW(powers(0, kUnknown, 1320, 100)).has_value());
    TEST_ASSERT_FALSE(usedW(powers(0, 212, kUnknown, 100)).has_value());
    TEST_ASSERT_FALSE(usedW(powers(0, 212, 1320, kUnknown)).has_value());
}

Used usedOf(const std::vector<Sample>& oldestFirst, const DaySpan& day) {
    const size_t n = oldestFirst.size();
    return usedIn([&](size_t i, Sample& out) { return i < n ? (out = oldestFirst[n - 1 - i], true) : false; }, n, day);
}

void test_energy_used_is_the_days() {
    std::vector<Sample> h;
    for (int m = -60; m < 120; m++) h.push_back(powers(5000 + m, 0, 1200, -50));  // 60 W, from 11 PM to 2 AM
    Used u = usedOf(h, span(5000));
    TEST_ASSERT_EQUAL(120, u.wh);  // since midnight alone
    TEST_ASSERT_EQUAL(120, u.minutes);
    // Two hours off, then an hour with one reading missing: only what was measured.
    for (int m = 240; m < 300; m++) h.push_back(powers(5000 + m, m == 250 ? kUnknown : 0, 1200, -100));
    u = usedOf(h, span(5000));
    TEST_ASSERT_EQUAL(238, u.wh);
    TEST_ASSERT_EQUAL(179, u.minutes);
    // Minutes under 0 count too, or every day would come out high.
    u = usedOf({powers(5000, 0, 1200, -500), powers(5001, 0, 1200, 500)}, span(5000));
    TEST_ASSERT_EQUAL(0, u.wh);
    TEST_ASSERT_EQUAL(2, u.minutes);
    // The hub doesn't know the time.
    TEST_ASSERT_EQUAL(0, usedOf(h, DaySpan{}).minutes);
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
    RUN_TEST(test_run_out_level);
    RUN_TEST(test_run_out_words);
    RUN_TEST(test_run_out_never_and_unknown);
    RUN_TEST(test_fridge_states);
    RUN_TEST(test_fresh_follows_the_schedule);
    RUN_TEST(test_fridge_extremes_today);
    RUN_TEST(test_today_is_midnight_to_midnight);
    RUN_TEST(test_solar_total_is_the_days);
    RUN_TEST(test_solar_totals_agree_with_the_servers);
    RUN_TEST(test_what_a_minute_used);
    RUN_TEST(test_energy_used_is_the_days);
    RUN_TEST(test_warnings);
    RUN_TEST(test_lean_from_level);
    return UNITY_END();
}
