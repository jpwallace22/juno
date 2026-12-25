// The hub's settings store: versions, edits from Juno, copies from the server.
#include <unity.h>

#include <string>

#include "hub_settings.h"

using namespace hub;

void setUp() {}
void tearDown() {}

void test_defaults() {
    SettingsStore s;
    TEST_ASSERT_EQUAL(0, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(250, s.propaneFullMM(250));
    TEST_ASSERT_EQUAL_STRING("", s.propaneSensor().c_str());
}

void test_edit_merges_and_bumps_the_version() {
    SettingsStore s;
    TEST_ASSERT_TRUE(s.edit(R"({"t":"settings","v":99,"propaneFullMM":231.5})"));
    TEST_ASSERT_EQUAL(1, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(231.5, s.propaneFullMM(250));
    TEST_ASSERT_TRUE(s.edit(R"({"propaneSensor":"A1B2C3"})"));
    TEST_ASSERT_EQUAL(2, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(231.5, s.propaneFullMM(250));  // kept
    TEST_ASSERT_EQUAL_STRING("A1B2C3", s.propaneSensor().c_str());
    TEST_ASSERT_EQUAL_STRING(R"({"v":2,"propaneFullMM":231.5,"propaneSensor":"A1B2C3"})", s.json().c_str());
    TEST_ASSERT_FALSE(s.edit("[1,2]"));
    TEST_ASSERT_EQUAL(2, s.version());
}

void test_server_copy_only_when_newer() {
    SettingsStore s;
    s.edit(R"({"propaneFullMM":231})");
    s.edit(R"({"propaneFullMM":232})");  // v2
    TEST_ASSERT_FALSE(s.fromServer(R"({"t":"settings","v":2,"propaneFullMM":100})"));
    TEST_ASSERT_EQUAL_DOUBLE(232, s.propaneFullMM(250));
    TEST_ASSERT_TRUE(s.fromServer(R"({"t":"settings","v":5,"tz":"MST7MDT","future":{"batteryLow":{"on":true}}})"));
    TEST_ASSERT_EQUAL(5, s.version());
    TEST_ASSERT_EQUAL_STRING("MST7MDT", s.tz().c_str());
    TEST_ASSERT_EQUAL_DOUBLE(250, s.propaneFullMM(250));  // the server's copy is the whole object
    TEST_ASSERT_TRUE(s.json().find("\"t\"") == std::string::npos);
    TEST_ASSERT_TRUE(s.json().find("batteryLow") != std::string::npos);  // unknown fields kept
}

void test_load_and_bad_values() {
    SettingsStore s;
    s.load(R"({"v":7,"propaneFullMM":-3})");
    TEST_ASSERT_EQUAL(7, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(250, s.propaneFullMM(250));  // not positive: fallback
    s.load("garbage");
    TEST_ASSERT_EQUAL(7, s.version());  // unchanged
}

// "tilt zero" saves the sensor's level as [x, y, z]; anything else reads as unset.
void test_level() {
    SettingsStore s;
    TEST_ASSERT_FALSE(s.level().has_value());
    s.edit(R"({"level":[0.023,-0.992,0.152]})");
    TEST_ASSERT_TRUE(s.level().has_value());
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -0.992, s.level()->y);
    s.edit(R"({"level":[1,2]})");
    TEST_ASSERT_FALSE(s.level().has_value());
}

// Minutes without a touch before the screen goes dark; 0 is never, which isn't the same as unset.
void test_screen_sleep() {
    SettingsStore s;
    TEST_ASSERT_EQUAL(2, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":10})");
    TEST_ASSERT_EQUAL(10, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":0})");
    TEST_ASSERT_EQUAL(0, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":-3})");
    TEST_ASSERT_EQUAL(2, s.screenSleepMin());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_level);
    RUN_TEST(test_screen_sleep);
    RUN_TEST(test_defaults);
    RUN_TEST(test_edit_merges_and_bumps_the_version);
    RUN_TEST(test_server_copy_only_when_newer);
    RUN_TEST(test_load_and_bad_values);
    return UNITY_END();
}
