// The heater's target against a pretend heater, and the list of presses. Nothing here reaches a real one.
#include <unity.h>

#include <fstream>

#include "fan.h"
#include "heater_target.h"
#include "press_list.h"
#include "press_messages.h"

using namespace hub;
using St = PressList::St;
using Dev = PressList::Dev;

namespace {
/// Takes a frame, and shows it 3 s later. Off and in manual it can keep quiet about the set temperature.
struct Heater {
    juno::velit::Status now;
    struct Coming {
        Millis at;
        std::vector<uint8_t> frame;
    };
    std::vector<Coming> coming;
    int frames = 0;
    bool deaf = false, quiet = false;

    void take(const std::vector<uint8_t>& f, Millis t) {
        frames++;
        if (!deaf) coming.push_back({t + 3 * kSecond, f});
    }
    void pass(Millis t) {
        while (!coming.empty() && coming.front().at <= t) {
            const auto f = coming.front().frame;
            coming.erase(coming.begin());
            for (const bool thermostat : {false, true}) {
                if (f == juno::velit::turnOn(thermostat)) now.machineState = 1, now.thermostatMode = thermostat;
                if (f == juno::velit::setMode(thermostat)) now.thermostatMode = thermostat;
            }
            if (f == juno::velit::turnOff()) now.machineState = 2;
            for (int n = 0; n < 100; n++) {
                if (f == juno::velit::setTemp(uint8_t(n)) && !quiet) now.setTemp = n;
                if (f == juno::velit::setGear(uint8_t(n))) now.gear = n;
            }
        }
    }
};

struct Van {
    HeaterTarget target;
    PressList list;
    Heater heater;
    Millis t = 100 * kSecond;

    void press(const char* id, const char* json) {
        JsonDocument d;
        deserializeJson(d, json);
        const HeaterWant w = readHeaterCommand(d.as<JsonVariantConst>());
        list.take(id, Dev::heater, HeaterTarget::partsOf(w), target.ask(w), t);
    }
    /// As the devices' task does it, each second.
    void run(int seconds) {
        for (int i = 0; i < seconds; i++) {
            heater.pass(t);
            const auto r = target.read(heater.now, t);
            list.met(Dev::heater, r.met);
            list.failed(Dev::heater, r.failed, "no change");
            if (const auto f = target.next()) heater.take(f->bytes, t), target.sent(f->parts, t);
            t += kSecond;
        }
    }
    St how(const char* id) const { return list.find(id)->st; }
};
}  // namespace

void setUp() {}
void tearDown() {}

void test_on_then_71() {
    Van v;
    v.press("a", R"({"on":true})");
    v.press("b", R"({"temp":71})");
    TEST_ASSERT_TRUE(v.target.want().on == true && v.target.want().thermostat == true && v.target.want().temp == 71);
    v.run(10);
    TEST_ASSERT_TRUE(v.heater.now.isOn() && v.heater.now.thermostatMode);
    TEST_ASSERT_EQUAL(71, v.heater.now.setTemp);
    TEST_ASSERT_EQUAL(2, v.heater.frames);
    TEST_ASSERT_TRUE(v.how("a") == St::done && v.how("b") == St::done);
    TEST_ASSERT_TRUE(v.target.empty());
}

void test_off_while_starting_goes_out_at_once() {
    Van v;
    v.press("a", R"({"on":true})");
    v.run(1);
    v.press("b", R"({"on":false})");
    TEST_ASSERT_TRUE(v.how("a") == St::overtaken);
    v.run(1);
    TEST_ASSERT_EQUAL(2, v.heater.frames);  // though it still reads as off
    v.run(8);
    TEST_ASSERT_FALSE(v.heater.now.isOn());
    TEST_ASSERT_TRUE(v.how("b") == St::done);
    TEST_ASSERT_EQUAL(2, v.heater.frames);
}

void test_off_goes_before_a_temperature_being_waited_for() {
    Van v;
    v.heater.now.machineState = 1, v.heater.now.thermostatMode = true;
    v.heater.deaf = true;
    v.press("a", R"({"temp":71})");
    v.run(1);
    v.heater.deaf = false;
    v.press("b", R"({"on":false})");
    v.run(1);
    TEST_ASSERT_EQUAL(2, v.heater.frames);
    v.run(10);
    TEST_ASSERT_TRUE(v.how("b") == St::done);
}

void test_already_so_sends_nothing() {
    Van v;
    v.heater.now.setTemp = 68;
    v.press("a", R"({"temp":68})");
    v.press("b", R"({"on":false})");
    v.run(1);
    TEST_ASSERT_EQUAL(0, v.heater.frames);
    TEST_ASSERT_TRUE(v.how("a") == St::done && v.how("b") == St::done);
}

void test_one_part_that_doesnt_take_isnt_repeated() {
    Van v;
    v.heater.deaf = true;
    v.press("a", R"({"on":true})");
    v.run(12);
    TEST_ASSERT_EQUAL(1, v.heater.frames);
    TEST_ASSERT_TRUE(v.how("a") == St::failed);
    TEST_ASSERT_EQUAL_STRING("no change", v.list.find("a")->why.c_str());
    v.heater.deaf = false;
    v.press("b", R"({"gear":4})");
    v.run(6);
    TEST_ASSERT_TRUE(v.how("b") == St::done);
}

/// Off, or in manual, it needn't show a set temperature: that isn't a failure.
void test_what_isnt_in_effect_doesnt_fail() {
    Van v;
    v.heater.quiet = true;
    v.press("a", R"({"temp":71})");
    v.run(12);
    TEST_ASSERT_EQUAL(1, v.heater.frames);
    TEST_ASSERT_TRUE(v.how("a") == St::done);
}

void test_its_own_remote_is_left_alone() {
    Van v;
    v.press("a", R"({"on":true})");
    v.run(10);
    v.heater.now.machineState = 0;
    v.run(10);
    TEST_ASSERT_EQUAL(1, v.heater.frames);
}

void test_out_of_reach() {
    Van v;
    v.press("a", R"({"on":true,"temp":70})");
    v.list.failed(Dev::heater, v.target.drop(), "heater-not-responding");
    TEST_ASSERT_TRUE(v.how("a") == St::failed && v.target.empty());
}

void test_overtaken_in_part() {
    PressList l;
    l.take("a", Dev::fan, 3, 3, 1000);
    l.met(Dev::fan, 1);
    l.take("b", Dev::fan, 2, 2, 2000);
    TEST_ASSERT_TRUE(l.find("a")->st == St::done);  // what it still stood for was met
    l.take("h", Dev::heater, 2, 2, 2000);
    TEST_ASSERT_TRUE(l.find("b")->st == St::working);  // another device's
    TEST_ASSERT_EQUAL(1, l.ended().size());
    TEST_ASSERT_EQUAL(0, l.ended().size());
}

/// The fan's: a mode takes over a speed, and a timer stands beside it.
void test_the_fans_parts() {
    fan::Request speed, mode, timer;
    speed.speed = 6, mode.mode = fan::Mode::off, timer.timerMin = 30;
    PressList l;
    l.take("a", Dev::fan, fan::partsOf(speed), fan::partsOf(speed), 1000);
    l.take("b", Dev::fan, fan::partsOf(timer), fan::partsOf(timer), 1100);
    TEST_ASSERT_TRUE(l.find("a")->st == St::working);
    l.take("c", Dev::fan, fan::partsOf(mode), fan::kAllParts, 1200);
    TEST_ASSERT_TRUE(l.find("a")->st == St::overtaken && l.find("b")->st == St::overtaken);
    l.failed(Dev::fan, fan::kAllParts, "no change");
    TEST_ASSERT_TRUE(l.find("c")->st == St::failed && !l.working(Dev::fan));
}

void test_the_last_twelve() {
    PressList l;
    TEST_ASSERT_TRUE(l.from() == 0);
    l.take("first", Dev::heater, 1, 1, 1000);
    for (int i = 0; i < 13; i++) l.refuse("r" + std::to_string(i), Dev::fan, "late", 2000 + i);
    TEST_ASSERT_EQUAL(PressList::kKept, l.all().size());
    TEST_ASSERT_TRUE(l.find("first").has_value());  // still under way
    TEST_ASSERT_FALSE(l.find("r1").has_value());
    TEST_ASSERT_TRUE(l.from() == 2001);
}

/// The apps' tests read the same example.
void test_as_sent() {
    std::ifstream file(PRESSES_PATH);
    JsonDocument ex;
    TEST_ASSERT_TRUE(deserializeJson(ex, file) == DeserializationError::Ok);
    PressList l;
    l.take(ex["ids"][0].as<std::string>(), Dev::heater, 1, 1, 4000);
    l.refuse(ex["ids"][1].as<std::string>(), Dev::fan, "late", 4100);
    JsonDocument d;
    write(d.to<JsonObject>(), l, 5000, 1798480000123);
    std::string got, want;
    serializeJson(d, got);
    serializeJson(ex["presses"], want);
    TEST_ASSERT_EQUAL_STRING(want.c_str(), got.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_on_then_71);
    RUN_TEST(test_off_while_starting_goes_out_at_once);
    RUN_TEST(test_off_goes_before_a_temperature_being_waited_for);
    RUN_TEST(test_already_so_sends_nothing);
    RUN_TEST(test_one_part_that_doesnt_take_isnt_repeated);
    RUN_TEST(test_what_isnt_in_effect_doesnt_fail);
    RUN_TEST(test_its_own_remote_is_left_alone);
    RUN_TEST(test_out_of_reach);
    RUN_TEST(test_overtaken_in_part);
    RUN_TEST(test_the_fans_parts);
    RUN_TEST(test_the_last_twelve);
    RUN_TEST(test_as_sent);
    return UNITY_END();
}
