// The heater's and fan's words and looks: the same cases as the phone's (JunoKit DeviceStateTests), and only
// "running" is solid.
#include <unity.h>

#include "device_state.h"

using namespace hub;
using Look = DeviceState::Look;

void setUp() {}
void tearDown() {}

static void is(const DeviceState& d, Look look, const char* word, const char* line = "", const char* note = "",
               int bar = 0, bool fault = false) {
    TEST_ASSERT_EQUAL_STRING(word, d.word.c_str());
    TEST_ASSERT_TRUE_MESSAGE(d.look == look, word);
    TEST_ASSERT_EQUAL_STRING(line, d.line.c_str());
    TEST_ASSERT_EQUAL_STRING(note, d.note.c_str());
    TEST_ASSERT_EQUAL(bar, d.bar);
    TEST_ASSERT_EQUAL(fault, d.fault);
}
static juno::velit::Status heater(int state, bool thermostat = true) {
    juno::velit::Status s;
    s.machineState = state, s.thermostatMode = thermostat, s.setTemp = 70, s.fahrenheit = true, s.gear = 3;
    return s;
}
static fan::View fanIn(fan::Mode m, int speed = 0, bool lid = true) {
    fan::View v;
    v.known = v.reachable = true;
    v.mode = m, v.speed = speed, v.running = speed > 0, v.lidOpen = lid, v.setTemp = 72;
    return v;
}

void test_heater_states() {
    is(heaterState(heater(0)), Look::off, "Off");
    is(heaterState(heater(1)), Look::running, "Heating", "to 70°", "Thermostat");
    is(heaterState(heater(1, false)), Look::running, "Heating", "Manual", "", 3);
    TEST_ASSERT_EQUAL(5, heaterState(heater(1, false)).barOf);
    is(heaterState(heater(2)), Look::waiting, "Cooling", "", "Shutting down");
    is(heaterState(heater(3)), Look::waiting, "Waiting", "set 70°", "Thermostat");
    is(heaterState(heater(5)), Look::off, "Clean complete");
}

void test_heater_taps_and_problems() {
    is(heaterState(heater(0), true), Look::waiting, "Starting…", "to 70°", "Thermostat");
    is(heaterState(heater(0, false), true), Look::waiting, "Starting…", "Manual");
    is(heaterState(heater(1), false), Look::waiting, "Stopping…");
    // The problem takes the other lines' place, in either state.
    is(heaterState(heater(0), std::nullopt, "no response"), Look::off, "Off", "", "No response", 0, true);
    is(heaterState(heater(1), std::nullopt, "Fault 14: CO exceeded"), Look::running, "Heating", "",
       "Fault 14: CO exceeded", 0, true);
}

void test_fan_states() {
    is(fanState({}), Look::unknown, "–");
    is(fanState(fanIn(fan::Mode::off, 0, false)), Look::off, "Off", "", "Lid closed");
    is(fanState(fanIn(fan::Mode::vent)), Look::off, "Vent", "", "Lid open, fan off");
    is(fanState(fanIn(fan::Mode::automatic)), Look::waiting, "Waiting", "Auto 72°", "0 W");
    fan::View v = fanIn(fan::Mode::automatic, 3);
    v.watts = 8.2;
    is(fanState(v), Look::running, "Running", "Auto 72°", "8 W", 3);
    v.note = "no change";
    is(fanState(v), Look::running, "Running", "", "No change", 3, true);
    v = fanIn(fan::Mode::manual, 6), v.timerLeftS = 2700;
    is(fanState(v), Look::running, "Running", "Manual", "45m left", 6);
    is(fanState(fanIn(fan::Mode::manual, 9, false)), Look::running, "Running", "Manual", "Recirc", 9);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_heater_states);
    RUN_TEST(test_heater_taps_and_problems);
    RUN_TEST(test_fan_states);
    return UNITY_END();
}
