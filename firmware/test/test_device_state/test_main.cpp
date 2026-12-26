// The heater's and fan's words and looks, against the cases the phone's tests read too (fixtures/device_states.json).
#include <ArduinoJson.h>
#include <unity.h>

#include <fstream>
#include <sstream>

#include "device_state.h"

using namespace hub;

void setUp() {}
void tearDown() {}

static JsonDocument examples;

static juno::velit::Status heater(JsonObjectConst o) {
    juno::velit::Status s;
    s.machineState = o["state"], s.thermostatMode = o["thermo"], s.setTemp = o["set"], s.gear = o["gear"];
    s.fahrenheit = true;
    return s;
}
static fan::View fanIn(JsonObjectConst o) {
    fan::View v;
    v.known = v.reachable = true;
    const std::string mode = o["mode"];
    v.mode = mode == "off"    ? fan::Mode::off
             : mode == "vent" ? fan::Mode::vent
             : mode == "auto" ? fan::Mode::automatic
                              : fan::Mode::manual;
    v.running = o["running"], v.speed = o["speed"], v.lidOpen = o["lidOpen"], v.airOut = o["airOut"];
    v.setTemp = o["set"], v.timerLeftS = o["timerS"], v.watts = o["w"];
    return v;
}

void test_every_state() {
    constexpr const char* kLooks[] = {"unknown", "off", "waiting", "running"};  // by Look
    for (JsonObjectConst c : examples["cases"].as<JsonArrayConst>()) {
        const char* name = c["name"];
        const std::string problem = c["problem"] | "";
        DeviceState d;
        if (c["heater"].is<JsonObjectConst>()) {
            const auto starting = c["starting"].is<bool>() ? std::optional(c["starting"].as<bool>()) : std::nullopt;
            d = heaterState(heater(c["heater"]), starting, problem);
        } else if (c["dish"].is<JsonObjectConst>()) {
            juno::starlink::Summary s;
            const std::string state = c["dish"]["state"];
            using State = juno::starlink::State;
            s.state = state == "online"       ? State::online
                      : state == "obstructed" ? State::obstructed
                      : state == "noSignal"   ? State::noSignal
                      : state == "offline"    ? State::offline
                                              : State::accountIssue;
            if (c["dish"]["latencyMs"].is<double>()) s.latencyMs = c["dish"]["latencyMs"].as<double>();
            d = spaceBeamState(s, false, problem);
        } else {
            fan::View v = fanIn(c["fan"]);
            v.note = problem;
            d = fanState(v);
        }
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c["look"], kLooks[int(d.look)], name);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c["word"], d.word.c_str(), name);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c["line"], d.line.c_str(), name);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c["note"], d.note.c_str(), name);
        TEST_ASSERT_EQUAL_MESSAGE(c["bar"].as<int>(), d.bar, name);
        TEST_ASSERT_EQUAL_MESSAGE(c["barOf"].as<int>(), d.barOf, name);
        TEST_ASSERT_EQUAL_MESSAGE(c["fault"].as<bool>(), d.fault, name);
    }
}

void test_never_heard() {
    TEST_ASSERT_TRUE(fanState({}).look == DeviceState::Look::unknown);
    TEST_ASSERT_EQUAL_STRING("–", fanState({}).word.c_str());
}

/// The fan's own notes come in lower case; the page's sentence starts with a capital.
void test_a_problem_starts_with_a_capital() {
    TEST_ASSERT_EQUAL_STRING("No response", heaterState({}, std::nullopt, "no response").note.c_str());
}

int main(int, char**) {
    std::ifstream f(DEVICE_STATES_PATH);
    std::stringstream all;
    all << f.rdbuf();
    UNITY_BEGIN();
    if (deserializeJson(examples, all.str()) || examples["cases"].size() == 0)
        return printf("can't read %s\n", DEVICE_STATES_PATH), 1;
    RUN_TEST(test_every_state);
    RUN_TEST(test_never_heard);
    RUN_TEST(test_a_problem_starts_with_a_capital);
    return UNITY_END();
}
