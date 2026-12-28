// The hub's settings store: versions, edits from Juno, copies from the server.
#include <unity.h>

#include <ArduinoJson.h>

#include <fstream>
#include <sstream>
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
    TEST_ASSERT_TRUE(s.edit(R"({"t":"settings","v":99,"propaneFullMM":231.5})", 1000, 0));
    TEST_ASSERT_EQUAL(1, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(231.5, s.propaneFullMM(250));
    TEST_ASSERT_TRUE(s.edit(R"({"propaneSensor":"A1B2C3"})", 1000, 0));
    TEST_ASSERT_EQUAL(2, s.version());
    TEST_ASSERT_EQUAL_DOUBLE(231.5, s.propaneFullMM(250));  // kept
    TEST_ASSERT_EQUAL_STRING("A1B2C3", s.propaneSensor().c_str());
    TEST_ASSERT_EQUAL_STRING(
        R"({"v":2,"propaneFullMM":231.5,"propaneSensor":"A1B2C3","times":{"propaneFullMM":1000,"propaneSensor":1000},"timesV":2})",
        s.json().c_str());
    TEST_ASSERT_FALSE(s.edit("[1,2]", 1000, 0));
    TEST_ASSERT_EQUAL(2, s.version());
}

void test_server_copy_only_when_newer() {
    SettingsStore s;
    s.edit(R"({"propaneFullMM":231})", 1000, 0);
    s.edit(R"({"propaneFullMM":232})", 1000, 0);  // v2
    TEST_ASSERT_FALSE(s.fromServer(R"({"t":"settings","v":2,"propaneFullMM":100})", false, 1000));
    TEST_ASSERT_EQUAL_DOUBLE(232, s.propaneFullMM(250));
    TEST_ASSERT_TRUE(
        s.fromServer(R"({"t":"settings","v":5,"tz":"MST7MDT","future":{"batteryLow":{"on":true}}})", false, 1000));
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
    s.edit(R"({"level":[0.023,-0.992,0.152]})", 1000, 0);
    TEST_ASSERT_TRUE(s.level().has_value());
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -0.992, s.level()->y);
    s.edit(R"({"level":[1,2]})", 1000, 0);
    TEST_ASSERT_FALSE(s.level().has_value());
}

// Minutes without a touch before the screen goes dark; 0 is never, which isn't the same as unset.
void test_screen_sleep() {
    SettingsStore s;
    TEST_ASSERT_EQUAL(2, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":10})", 1000, 0);
    TEST_ASSERT_EQUAL(10, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":0})", 1000, 0);
    TEST_ASSERT_EQUAL(0, s.screenSleepMin());
    s.edit(R"({"screenSleepMin":-3})", 1000, 0);
    TEST_ASSERT_EQUAL(2, s.screenSleepMin());
}

namespace {
JsonDocument examples() {
    std::ifstream f(SETTINGS_PATH);
    std::stringstream text;
    text << f.rdbuf();
    JsonDocument d;
    TEST_ASSERT_FALSE_MESSAGE(bool(deserializeJson(d, text.str())), SETTINGS_PATH);
    return d;
}
std::string text(JsonVariantConst v) {
    std::string out;
    serializeJson(v, out);
    return out;
}
void same(JsonVariantConst want, const std::string& got, const std::string& name) {
    JsonDocument g;
    deserializeJson(g, got);
    const std::string message = name + ": " + got;
    TEST_ASSERT_TRUE_MESSAGE(want == g.as<JsonVariantConst>(), message.c_str());
}
}  // namespace

// The examples the server's tests read too. The other end gets the result and combines it with what it has: the same,
// however often.
void test_combining_as_the_server_does() {
    const JsonDocument d = examples();
    TEST_ASSERT_GREATER_THAN(10, int(d["combine"].size()));
    for (JsonObjectConst e : d["combine"].as<JsonArrayConst>()) {
        const std::string hub = text(e["hub"]), server = text(e["server"]), result = text(e["result"]);
        const uint32_t now = e["now"];
        same(e["result"], combineSettings(hub, server, now), e["name"]);
        same(e["result"], combineSettings(hub, result, now + 50), e["name"]);
        same(e["result"], combineSettings(result, server, now + 50), e["name"]);
        same(e["result"], combineSettings(result, result, now + 50), e["name"]);
    }
    TEST_ASSERT_GREATER_THAN(4, int(d["edit"].size()));
    for (JsonObjectConst e : d["edit"].as<JsonArrayConst>())
        same(e["result"], editSettings(text(e["from"]), text(e["change"]), e["now"]), e["name"]);
}

// Changed while the hub didn't know the time: 0 until it learns it in the same run, then when it was changed.
void test_edits_without_the_time() {
    SettingsStore s;
    s.edit(R"({"tz":"A"})", 1000, 0);
    s.edit(R"({"keep":false})", 0, 5 * kMinute);
    JsonDocument want;
    deserializeJson(want, R"({"v":2,"tz":"A","keep":false,"times":{"tz":1000,"keep":0},"timesV":2})");
    same(want, s.json(), "without the time");
    const auto epochAt = [](Millis up) { return uint32_t(2000 + up / kSecond); };
    TEST_ASSERT_TRUE(s.dateEdits(epochAt));
    want["times"]["keep"] = 2300;
    same(want, s.json(), "once it's known");
    TEST_ASSERT_FALSE(s.dateEdits(epochAt));

    // From an earlier run: nobody can say when. It wins at the next meeting, and is dated then.
    SettingsStore later;
    later.load(R"({"v":2,"keep":false,"times":{"keep":0},"timesV":2})");
    TEST_ASSERT_FALSE(later.dateEdits(epochAt));
    TEST_ASSERT_TRUE(
        later.fromServer(R"({"t":"settings","v":3,"keep":true,"times":{"keep":2500},"timesV":3})", true, 3000));
    TEST_ASSERT_FALSE(later.keep());
}

// A server that keeps no times: today's rule, and the times it passes back aren't trusted afterwards.
void test_older_server() {
    SettingsStore s;
    s.edit(R"({"tz":"A"})", 1000, 0);
    TEST_ASSERT_TRUE(s.fromServer(R"({"v":2,"tz":"B","times":{"tz":1000},"timesV":1})", false, 3000));
    TEST_ASSERT_EQUAL_STRING("B", s.tz().c_str());
    s.edit(R"({"tz":"C"})", 4000, 0);
    TEST_ASSERT_EQUAL_STRING(R"({"v":3,"tz":"C"})", s.json().c_str());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_level);
    RUN_TEST(test_combining_as_the_server_does);
    RUN_TEST(test_edits_without_the_time);
    RUN_TEST(test_older_server);
    RUN_TEST(test_screen_sleep);
    RUN_TEST(test_defaults);
    RUN_TEST(test_edit_merges_and_bumps_the_version);
    RUN_TEST(test_server_copy_only_when_newer);
    RUN_TEST(test_load_and_bad_values);
    return UNITY_END();
}
