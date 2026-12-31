// The fan's messages and its place in history and notifications. The examples (fixtures/fan.json) are the same
// ones the server's and Juno's tests read, so all of them agree.
#include <unity.h>

#include <fstream>
#include <sstream>
#include <string>

#include "fan_messages.h"
#include "hub_settings.h"
#include "problem_catalog.h"
#include "readings.h"
#include "sample_row.h"

using namespace hub;

void setUp() {}
void tearDown() {}

static JsonDocument examples;

static std::string text(JsonVariantConst v) {
    std::string s;
    serializeJson(v, s);
    return s;
}

static fan::View example() {
    fan::View v;
    v.known = v.reachable = true;
    v.mode = fan::Mode::manual, v.running = true, v.speed = 6;
    v.lidOpen = true, v.airOut = false, v.setTemp = 72, v.timerLeftS = 2220;
    v.watts = 31.24, v.busy = true, v.note = "no change";
    return v;
}

void test_snapshot() {
    JsonDocument d;
    fan::write(d.to<JsonObject>(), example());
    TEST_ASSERT_EQUAL_STRING(text(examples["snapshot"]).c_str(), text(d).c_str());
}

void test_snapshot_of_every_mode() {
    const std::pair<fan::Mode, const char*> all[] = {{fan::Mode::off, "off"},
                                                     {fan::Mode::vent, "vent"},
                                                     {fan::Mode::automatic, "auto"},
                                                     {fan::Mode::manual, "manual"}};
    for (auto [mode, name] : all) {
        fan::View v;
        v.mode = mode;
        JsonDocument d;
        fan::write(d.to<JsonObject>(), v);
        TEST_ASSERT_EQUAL_STRING(name, d["mode"] | "");
        TEST_ASSERT_TRUE(d["note"].isNull());  // only when there's something to say
        d["set"] = 80;
        JsonDocument c;
        c["mode"] = name;
        TEST_ASSERT_TRUE(fan::readCommand(c).request->mode == mode);  // and asked for by the same name
    }
}

void test_commands() {
    JsonObjectConst c = examples["commands"];
    const auto speed = fan::readCommand(c["speed"]).request;
    TEST_ASSERT_TRUE(speed && speed->mode == fan::Mode::manual && speed->speed == 6);
    TEST_ASSERT_FALSE(speed->airOut || speed->lidOpen || speed->setTemp || speed->timerMin ||
                      speed->resync);  // not asked: left alone
    const auto automatic = fan::readCommand(c["auto"]).request;
    TEST_ASSERT_TRUE(automatic && automatic->mode == fan::Mode::automatic && automatic->airOut == true &&
                     automatic->setTemp == 72);
    const auto lid = fan::readCommand(c["lid"]).request;
    TEST_ASSERT_TRUE(lid && lid->lidOpen == false && !lid->mode);
    TEST_ASSERT_TRUE(fan::readCommand(c["timer"]).request->timerMin == 45);
    TEST_ASSERT_TRUE(fan::readCommand(c["resync"]).request->resync);
}

void test_a_request_written_reads_back() {
    for (const char* json : {R"({"mode":"manual","speed":6,"airOut":false,"lidOpen":true,"set":72,"timer":45})",
                             R"({"timer":0})", R"({"resync":true})"}) {
        JsonDocument in, out;
        TEST_ASSERT_FALSE(deserializeJson(in, json));
        hub::fan::write(out.to<JsonObject>(), *hub::fan::readCommand(in.as<JsonVariantConst>()).request);
        std::string back;
        serializeJson(out, back);
        TEST_ASSERT_EQUAL_STRING(json, back.c_str());
    }
}

void test_commands_that_say_nothing() {
    auto why = [](const char* json) {
        JsonDocument d;
        deserializeJson(d, json);
        const auto c = fan::readCommand(d);
        TEST_ASSERT_FALSE(c.request.has_value());
        return std::string(c.why);
    };
    TEST_ASSERT_EQUAL_STRING("nothing to do", why("{}").c_str());
    TEST_ASSERT_EQUAL_STRING("nothing to do", why(R"({"resync":false})").c_str());
    TEST_ASSERT_EQUAL_STRING("bad command", why("null").c_str());
    TEST_ASSERT_EQUAL_STRING("bad command", why("[1]").c_str());
    // Never half of a command: a part that can't be read stops all of it.
    TEST_ASSERT_EQUAL_STRING("bad command", why(R"({"mode":"turbo","speed":6})").c_str());
    TEST_ASSERT_EQUAL_STRING("bad command", why(R"({"mode":"manual","speed":"fast"})").c_str());
    TEST_ASSERT_EQUAL_STRING("bad command", why(R"({"lidOpen":1})").c_str());
}

void test_history_row() {
    const int64_t boot = 29500000 - 77;
    const auto s = readRow(examples["row"], boot);
    TEST_ASSERT_TRUE(s.has_value());
    TEST_ASSERT_EQUAL(77, s->upMin);
    TEST_ASSERT_EQUAL(88, s->batterySoc);
    TEST_ASSERT_EQUAL(-52, s->batteryDeciA);
    TEST_ASSERT_EQUAL(640, s->co2Ppm);
    TEST_ASSERT_EQUAL(6, s->fanSpeed);
    TEST_ASSERT_EQUAL(3, s->fanMode);
    TEST_ASSERT_EQUAL(0, s->chargerState);
    TEST_ASSERT_EQUAL(243, s->dishDeciW);
    TEST_ASSERT_EQUAL(187, s->fanDeciW);
    JsonDocument d;
    writeRow(d.to<JsonArray>(), *s, 29500000);
    TEST_ASSERT_EQUAL_STRING(text(examples["row"]).c_str(), text(d).c_str());
}

void test_older_rows_still_read() {
    JsonDocument d;
    d.set(examples["row"]);
    d.remove(19), d.remove(18), d.remove(17);  // before the charger's state, and Space Beam's and the fan's watts
    const auto before = readRow(d.as<JsonArrayConst>(), 0);
    TEST_ASSERT_TRUE(before && before->fanMode == 3 && before->chargerState == 0xFF && before->dishDeciW == kUnknown &&
                     before->fanDeciW == kUnknown);
    d.remove(16);  // before energy used
    TEST_ASSERT_TRUE(readRow(d.as<JsonArrayConst>(), 0)->fanMode == 3);
    d.remove(15), d.remove(14);  // before the fan
    auto s = readRow(d.as<JsonArrayConst>(), 0);
    TEST_ASSERT_TRUE(s && s->co2Ppm == 640 && s->fanSpeed == kUnknown && s->fanMode == 0xFF);
    d.remove(13);  // before the CO2 sensor
    s = readRow(d.as<JsonArrayConst>(), 0);
    TEST_ASSERT_TRUE(s && s->dishLatencyMs == 46 && s->co2Ppm == kUnknown);
    d.remove(12);
    TEST_ASSERT_FALSE(readRow(d.as<JsonArrayConst>(), 0).has_value());
}

void test_unknown_is_null_both_ways() {
    const Sample s = takeSample(VanState{}, kMinute);
    JsonDocument d;
    writeRow(d.to<JsonArray>(), s, 5);
    TEST_ASSERT_EQUAL(20, d.size());
    for (size_t i = 1; i < 20; i++) TEST_ASSERT_TRUE(d[i].isNull());
    const auto back = readRow(d.as<JsonArrayConst>(), 5);
    TEST_ASSERT_TRUE(back && back->fanSpeed == kUnknown && back->fanMode == 0xFF && back->heaterState == 0xFF &&
                     back->chargerState == 0xFF && back->dishDeciW == kUnknown && back->fanDeciW == kUnknown &&
                     back->batterySoc == kUnknown);
}

void test_history_records_the_fan() {
    VanState v;
    v.fan = example();
    v.fanAt = kMinute;
    Sample s = takeSample(v, 2 * kMinute);
    TEST_ASSERT_EQUAL(6, s.fanSpeed);
    TEST_ASSERT_EQUAL(3, s.fanMode);
    TEST_ASSERT_EQUAL(std::lround(v.fan->watts * 10), s.fanDeciW);
    v.fan = fan::View{};  // off is a reading, not a gap
    s = takeSample(v, 2 * kMinute);
    TEST_ASSERT_EQUAL(0, s.fanSpeed);
    TEST_ASSERT_EQUAL(0, s.fanMode);
    TEST_ASSERT_EQUAL(0, s.fanDeciW);
    s = takeSample(v, 5 * kMinute);  // not heard for over 3 minutes
    TEST_ASSERT_EQUAL(kUnknown, s.fanSpeed);
    TEST_ASSERT_EQUAL(0xFF, s.fanMode);
    TEST_ASSERT_EQUAL(kUnknown, s.fanDeciW);
}

// The graph: ten minutes at speed 5 in a half hour still shows, as 1.7.
void test_day_graph_of_the_speed() {
    std::vector<Sample> hist;  // newest first
    for (int i = 0; i < 60; i++) {
        Sample s = takeSample(VanState{}, kMinute);
        s.upMin = 2000 - i;
        s.fanSpeed = i < 10 ? 5 : 0;
        hist.push_back(s);
    }
    DaySpan today;
    today.from = 1000, today.minutes = 24 * 60;
    const Day day = dayOf([&](size_t i, Sample& s) { return i < hist.size() ? (s = hist[i], true) : false; },
                          hist.size(), 2000, today);
    TEST_ASSERT_EQUAL(48, day.fan.points.size());
    TEST_ASSERT_EQUAL(17, day.fan.points[47]);  // tenths
    TEST_ASSERT_EQUAL(0, day.fan.points[46]);
    TEST_ASSERT_EQUAL(kUnknown, day.fan.points[45]);
    TEST_ASSERT_EQUAL(50, day.fan.hi);
    TEST_ASSERT_EQUAL(0, day.fan.lo);
}

void test_fresh_for_a_broadcast() {
    TEST_ASSERT_TRUE(readings::fresh(readings::Device::fan, kMinute, kMinute + 50 * kSecond));
    TEST_ASSERT_FALSE(readings::fresh(readings::Device::fan, kMinute, kMinute + 70 * kSecond));
}

void test_not_heard_notification() {
    ProblemTracker with;
    addProblemCatalog(with, "power on");
    auto find = [](const ProblemTracker& t) -> const ProblemKind* {
        for (const auto& k : t.kinds())
            if (k.key == "silent-fan") return &k;
        return nullptr;
    };
    const ProblemKind* k = find(with);
    TEST_ASSERT_NOT_NULL(k);
    TEST_ASSERT_TRUE(k->level == NotifyLevel::silent);
    TEST_ASSERT_EQUAL_STRING("fan", k->tap.c_str());
    TEST_ASSERT_EQUAL_STRING("Fan", k->groupTitle.c_str());

    VanState v;
    Millis now = kMinute;
    v.fanAt = now;
    std::vector<std::string> said;
    auto run = [&](int minutes) {
        for (int i = 0; i < minutes; i++) {
            now += kMinute;
            HistoryView h{[](size_t, Sample&) { return false; }, 0, int32_t(now / kMinute)};
            for (auto& c : with.update({v, now, PropaneTank{}, h})) said.push_back(c.text);
        }
    };
    run(29);
    TEST_ASSERT_EQUAL(0, said.size());
    run(2);
    TEST_ASSERT_EQUAL(1, said.size());
    TEST_ASSERT_EQUAL_STRING("Fan not heard for 30 min", said[0].c_str());
    v.fanAt = now;
    run(1);
    TEST_ASSERT_EQUAL(2, said.size());
    TEST_ASSERT_EQUAL_STRING("Fan back", said[1].c_str());
}

int main(int, char**) {
    std::ifstream f(FAN_MESSAGES_PATH);
    std::stringstream all;
    all << f.rdbuf();
    UNITY_BEGIN();
    if (deserializeJson(examples, all.str())) return printf("can't read %s\n", FAN_MESSAGES_PATH), 1;
    RUN_TEST(test_snapshot);
    RUN_TEST(test_snapshot_of_every_mode);
    RUN_TEST(test_commands);
    RUN_TEST(test_a_request_written_reads_back);
    RUN_TEST(test_commands_that_say_nothing);
    RUN_TEST(test_history_row);
    RUN_TEST(test_older_rows_still_read);
    RUN_TEST(test_unknown_is_null_both_ways);
    RUN_TEST(test_history_records_the_fan);
    RUN_TEST(test_day_graph_of_the_speed);
    RUN_TEST(test_fresh_for_a_broadcast);
    RUN_TEST(test_not_heard_notification);
    return UNITY_END();
}
