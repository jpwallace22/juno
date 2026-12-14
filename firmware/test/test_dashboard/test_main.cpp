// The screen's view model: what each tile says and how it's toned, from the hub's state.
#include <unity.h>

#include <string>

#include "dashboard.h"

using namespace hub;

void setUp() {}
void tearDown() {}

static const Millis kNow = 10 * kMinute;

static VanState withBattery(int soc, double amps, Millis at = kNow) {
    VanState v;
    juno::redodo::Reading b;
    b.socPercent = soc;
    b.volts = 13.21;
    b.amps = amps;
    b.remainingAh = 280.0 * soc / 100;
    b.capacityAh = 280;
    v.battery = b;
    v.batteryAt = at;
    return v;
}

void test_nothing_heard_shows_dashes() {
    const Dashboard d = makeDashboard(VanState{}, kNow);
    for (const Cell* c : {&d.battery, &d.inside, &d.solar, &d.heater, &d.fridge, &d.propane, &d.air}) {
        TEST_ASSERT_EQUAL_STRING("-", c->value.c_str());
        TEST_ASSERT_EQUAL_STRING("not heard yet", c->detail.c_str());
        TEST_ASSERT_TRUE(c->tone == Tone::dim);
    }
    TEST_ASSERT_EQUAL_STRING("Off", d.starlink.value.c_str());
    TEST_ASSERT_TRUE(d.batteryVA.empty());
}

void test_battery_tone_and_time_left() {
    Dashboard d = makeDashboard(withBattery(78, -4.0), kNow);
    TEST_ASSERT_EQUAL_STRING("78%", d.battery.value.c_str());
    TEST_ASSERT_TRUE(d.battery.tone == Tone::good);
    TEST_ASSERT_EQUAL_STRING("55 h left", d.battery.detail.c_str());  // 218.4 Ah / 4 A
    TEST_ASSERT_EQUAL_STRING("13.21 V   -4.0 A", d.batteryVA.c_str());

    TEST_ASSERT_TRUE(makeDashboard(withBattery(35, 0), kNow).battery.tone == Tone::warn);
    TEST_ASSERT_TRUE(makeDashboard(withBattery(10, 0), kNow).battery.tone == Tone::bad);
    // The shared estimate (readings::batteryEta): 140 Ah to go at 12 A.
    TEST_ASSERT_EQUAL_STRING("full in 12 h", makeDashboard(withBattery(50, 12), kNow).battery.detail.c_str());
    TEST_ASSERT_EQUAL_STRING("steady", makeDashboard(withBattery(50, 0.1), kNow).battery.detail.c_str());
}

// A reading that missed its schedule keeps its value but gets one tone, dim, and its age: never
// "good" then "dim" in the same update (that flip made the old screen redraw stale tiles every second).
// The schedule is the hub's (readings::fresh): idle, the battery is visited every 5 min.
void test_stale_reading_is_dim_with_its_age() {
    const Millis now = kNow + 12 * kMinute;
    const Dashboard d = makeDashboard(withBattery(78, -4.0), now);
    TEST_ASSERT_EQUAL_STRING("78%", d.battery.value.c_str());
    TEST_ASSERT_TRUE(d.battery.tone == Tone::dim);
    TEST_ASSERT_EQUAL_STRING("12 min ago", d.battery.detail.c_str());

    TEST_ASSERT_EQUAL_STRING("3 h ago", makeDashboard(withBattery(78, -4.0), kNow + 3 * 60 * kMinute).battery.detail.c_str());
    // Idle: 11 min is still on time. Watching (read every 5 s): 20 s is a missed read.
    TEST_ASSERT_TRUE(makeDashboard(withBattery(78, -4.0), kNow + 11 * kMinute).battery.tone == Tone::good);
    TEST_ASSERT_TRUE(makeDashboard(withBattery(78, -4.0), kNow + 20 * kSecond, {}, true).battery.tone == Tone::dim);
}

void test_heater_tones() {
    VanState v;
    juno::velit::Status h;
    h.machineState = 1;  // running
    h.thermostatMode = true;
    h.setTemp = 68;
    v.heater = h;
    v.heaterAt = kNow;
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("On", d.heater.value.c_str());
    TEST_ASSERT_TRUE(d.heater.tone == Tone::warn);
    TEST_ASSERT_EQUAL_STRING("Running   set 68°", d.heater.detail.c_str());

    v.heater->fault = 5;
    d = makeDashboard(v, kNow);
    TEST_ASSERT_TRUE(d.heater.tone == Tone::bad);
    TEST_ASSERT_EQUAL_STRING("fault 5", d.heater.detail.c_str());
}

void test_inside_uses_the_heaters_room_sensor_and_unit() {
    VanState v;
    juno::velit::Sensors s;
    s.roomTemp = 66;
    v.heaterSensors = s;
    juno::velit::Status h;
    h.fahrenheit = true;
    v.heater = h;
    v.heaterAt = kNow;
    const Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("66°", d.inside.value.c_str());
    TEST_ASSERT_EQUAL_STRING("", d.inside.detail.c_str());
}

void test_co2_in_plain_words() {
    VanState v;
    v.airAt = kNow;
    struct Case { int ppm; const char* word; const char* detail; Tone tone; };
    for (const Case& c : {Case{420, "Fresh", "420 ppm", Tone::normal}, Case{850, "Good", "850 ppm", Tone::normal},
                          Case{1100, "Stuffy", "1100 ppm", Tone::warn}, Case{1600, "Poor", "1600 ppm", Tone::warn},
                          Case{2400, "Bad", "2400 ppm", Tone::bad}}) {
        v.air = Air{c.ppm, 22, 40};
        const Dashboard d = makeDashboard(v, kNow);
        TEST_ASSERT_EQUAL_STRING(c.word, d.air.value.c_str());
        TEST_ASSERT_EQUAL_STRING(c.detail, d.air.detail.c_str());
        TEST_ASSERT_TRUE(d.air.tone == c.tone);
    }
}

void test_propane_as_percent_and_pounds() {
    VanState v;
    v.propaneTrustedAt = kNow;
    v.propaneTrustedMM = 165.2;  // 60 % of the way from empty (38) to full (250)
    Dashboard d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("60%", d.propane.value.c_str());
    TEST_ASSERT_EQUAL_STRING("6.3 lb left", d.propane.detail.c_str());
    TEST_ASSERT_TRUE(d.propane.tone == Tone::normal);
    v.propaneTrustedMM = 70;  // 15 %
    TEST_ASSERT_TRUE(makeDashboard(v, kNow).propane.tone == Tone::warn);
    v.propaneTrustedMM = 20;  // below the empty mark: 0 %, not negative
    d = makeDashboard(v, kNow);
    TEST_ASSERT_EQUAL_STRING("0%", d.propane.value.c_str());
    TEST_ASSERT_TRUE(d.propane.tone == Tone::bad);
    v.propaneTrustedMM = 300;  // above the full mark: 100 %
    TEST_ASSERT_EQUAL_STRING("100%", makeDashboard(v, kNow).propane.value.c_str());
}

void test_propane_uses_the_hubs_full_mark() {
    VanState v;
    v.propaneTrustedAt = kNow;
    v.propaneTrustedMM = 134;  // half of a tank measured full at 230 mm
    PropaneTank tank;
    tank.fullMM = 230;
    TEST_ASSERT_EQUAL_STRING("50%", makeDashboard(v, kNow, tank).propane.value.c_str());
}

void test_heater_page() {
    TEST_ASSERT_FALSE(makeHeaterPage(VanState{}, kNow).known);
    TEST_ASSERT_EQUAL_STRING("-", makeHeaterPage(VanState{}, kNow).state.c_str());
    VanState v;
    juno::velit::Status h;
    h.machineState = 1, h.thermostatMode = false, h.gear = 3, h.setTemp = 70, h.fahrenheit = true;
    v.heater = h, v.heaterAt = kNow;
    juno::velit::Sensors s;
    s.roomTemp = 87, s.supplyVolts = 13.3;
    v.heaterSensors = s;
    const HeaterPage p = makeHeaterPage(v, kNow);
    TEST_ASSERT_TRUE(p.known && p.on && !p.thermostat && p.fahrenheit);
    TEST_ASSERT_EQUAL(3, p.gear);
    TEST_ASSERT_EQUAL(70, p.setTemp);
    TEST_ASSERT_EQUAL_STRING("Running", p.state.c_str());
    TEST_ASSERT_EQUAL_STRING("13.3 V", p.supply.c_str());
    TEST_ASSERT_EQUAL_STRING("87°", p.inside.value.c_str());
    TEST_ASSERT_FALSE(p.coolingDown);
    v.heater->machineState = 2;
    TEST_ASSERT_TRUE(makeHeaterPage(v, kNow).coolingDown);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_heard_shows_dashes);
    RUN_TEST(test_battery_tone_and_time_left);
    RUN_TEST(test_stale_reading_is_dim_with_its_age);
    RUN_TEST(test_heater_tones);
    RUN_TEST(test_inside_uses_the_heaters_room_sensor_and_unit);
    RUN_TEST(test_co2_in_plain_words);
    RUN_TEST(test_propane_as_percent_and_pounds);
    RUN_TEST(test_propane_uses_the_hubs_full_mark);
    RUN_TEST(test_heater_page);
    return UNITY_END();
}
