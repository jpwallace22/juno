// Problems (docs/NOTIFICATIONS.md): start to clear, never twice, in simulated time.
#include <unity.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "problem_catalog.h"
#include "problems.h"

using namespace hub;
using Type = ProblemChange::Type;

void setUp() {}
void tearDown() {}

namespace {
/// A van, a clock, a history and a tracker with the whole catalogue.
struct Sim {
    VanState v;
    Millis now = kMinute;
    std::vector<Sample> hist;  // newest first
    ProblemTracker t;
    uint32_t epoch0 = 0;  // Unix time at the start of the hub; 0: it doesn't know the time
    explicit Sim(const char* reset = "power on", const char* crash = "", const std::string& saved = "",
                 const char* boot = "a") {
        addProblemCatalog(t, reset, crash);
        t.begin(boot, saved);
    }
    JsonDocument list() {
        JsonDocument d;
        t.list(d.to<JsonObject>(), epoch0 ? epoch0 + uint32_t(now / kSecond) : 0, [](uint32_t) { return "then"; });
        return d;
    }

    std::vector<ProblemChange> step(Millis dt = 0) {
        now += dt;
        HistoryView h{[this](size_t i, Sample& s) { return i < hist.size() ? (s = hist[i], true) : false; },
                      hist.size(), int32_t(now / kMinute)};
        return t.update({v, now, PropaneTank{}, h, epoch0 ? epoch0 + uint32_t(now / kSecond) : 0});
    }
    /// Steps a minute at a time for `minutes`, collecting the changes for `key`.
    std::vector<ProblemChange> run(int minutes, const std::string& key) {
        std::vector<ProblemChange> out;
        for (int i = 0; i < minutes; i++)
            for (auto& c : step(kMinute))
                if (c.kind->key == key) out.push_back(c);
        return out;
    }
    void battery(int soc) {
        juno::redodo::Reading b;
        b.socPercent = soc;
        v.battery = b;
        v.batteryAt = now;
    }
};
}  // namespace

// Held for its time before it starts, once; cleared with its words; one episode throughout.
void test_threshold_starts_once_and_clears() {
    Sim s;
    s.battery(24);
    TEST_ASSERT_EQUAL(0, int(s.run(4, "battery-low").size()));  // 4 min: not yet
    auto c = s.run(2, "battery-low");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_TRUE(c[0].type == Type::started);
    TEST_ASSERT_EQUAL_STRING("Battery low: 24 %", c[0].text.c_str());
    const std::string id = c[0].id;
    s.battery(27);  // above 25 but below the clear line: still low
    TEST_ASSERT_EQUAL(0, int(s.run(30, "battery-low").size()));
    s.battery(30);
    c = s.run(1, "battery-low");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_TRUE(c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL_STRING(id.c_str(), c[0].id.c_str());
    TEST_ASSERT_EQUAL_STRING("Battery back to 30 %", c[0].text.c_str());
}

// A reading that goes unknown changes nothing (the battery out of reach isn't "recovered").
void test_unknown_reading_keeps_state() {
    Sim s;
    s.battery(24);
    s.run(6, "battery-low");
    s.v.battery.reset();
    TEST_ASSERT_EQUAL(0, int(s.run(10, "battery-low").size()));
    TEST_ASSERT_EQUAL(1, int(s.t.active().size()));
}

// Propane low reminds once a day while it stays low.
void test_reminder_every_day() {
    Sim s;
    s.v.propaneTrustedMM = 50;  // ~6 %
    s.v.propaneTrustedAt = s.now;
    auto c = s.run(2 * 24 * 60 + 5, "propane-low");
    TEST_ASSERT_EQUAL(3, int(c.size()));
    TEST_ASSERT_TRUE(c[0].type == Type::started);
    TEST_ASSERT_TRUE(c[1].type == Type::reminder && c[2].type == Type::reminder);
    TEST_ASSERT_EQUAL_STRING(c[0].id.c_str(), c[2].id.c_str());
}

// Silent only once heard; "back" when heard again.
void test_silent_device() {
    Sim s;
    TEST_ASSERT_EQUAL(0, int(s.run(60, "silent-fridge").size()));  // never heard: not silent
    s.v.fridgeAt = s.now;
    auto c = s.run(31, "silent-fridge");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_EQUAL_STRING("Fridge sensor not heard for 30 min", c[0].text.c_str());
    s.v.fridgeAt = s.now;
    c = s.run(1, "silent-fridge");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL_STRING("Fridge sensor back", c[0].text.c_str());
}

// Fault 14 is its own (time-sensitive) problem; other faults the other.
void test_heater_faults() {
    Sim s;
    juno::velit::Status h;
    h.fault = 5;
    s.v.heater = h;
    auto all = s.step(kMinute);
    TEST_ASSERT_EQUAL(1, int(all.size()));
    TEST_ASSERT_EQUAL_STRING("heater-fault", all[0].kind->key.c_str());
    s.v.heater->fault = 14;
    all = s.step(kMinute);  // fault 5 clears, CO starts
    TEST_ASSERT_EQUAL(2, int(all.size()));
    std::set<std::string> keys{all[0].kind->key + ":" + changeTypeName(all[0].type),
                               all[1].kind->key + ":" + changeTypeName(all[1].type)};
    TEST_ASSERT_TRUE(keys.count("heater-fault:cleared") && keys.count("heater-co:started"));
}

// A crash restart notifies once and has nothing to clear; a planned one doesn't notify.
void test_crash_once() {
    Sim crashed("watchdog");
    auto c = crashed.run(10, "hub-crash");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_EQUAL_STRING("Hub restarted after a crash (watchdog)", c[0].text.c_str());
    TEST_ASSERT_EQUAL(0, int(crashed.t.active().size()));
    Sim planned("software");
    TEST_ASSERT_EQUAL(0, int(planned.run(10, "hub-crash").size()));
}

// Testing on demand: raise and clear any problem; release hands it back to its detector.
// With a crash report, the notification names what crashed instead of only the restart reason.
void test_crash_names_the_report() {
    Sim crashed("crash", "LoadProhibited in loopTask");
    auto c = crashed.run(10, "hub-crash");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_EQUAL_STRING("Hub restarted after a crash (LoadProhibited in loopTask)", c[0].text.c_str());
}

void test_force_and_release() {
    Sim s;
    TEST_ASSERT_FALSE(s.t.force("no-such-problem", true));
    TEST_ASSERT_TRUE(s.t.force("fridge-warm", true));
    auto c = s.run(1, "fridge-warm");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::started);
    TEST_ASSERT_EQUAL_STRING("Fridge warm: 42.3 °F for 30 min", c[0].text.c_str());  // the real wording
    s.t.force("fridge-warm", false);
    c = s.run(1, "fridge-warm");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL_STRING("Fridge cold again: 37 °F", c[0].text.c_str());
    for (const auto& k : s.t.kinds()) TEST_ASSERT_FALSE_MESSAGE(k.example.empty(), k.key.c_str());  // every one
    TEST_ASSERT_TRUE(s.t.release("fridge-warm"));
    TEST_ASSERT_EQUAL(0, int(s.run(5, "fridge-warm").size()));  // no fridge reading: nothing
}

// Battery not full in 3 days: only with 3 days of history; clears when it reaches 100.
void test_battery_not_full_in_3_days() {
    Sim s;
    s.now = 4 * kDay;
    auto fill = [&](int minutes, int16_t soc) {
        s.hist.clear();
        for (int m = 0; m < minutes; m++) {
            Sample x{};
            x.upMin = int32_t(s.now / kMinute) - m;
            x.batterySoc = soc;
            x.dishState = 0xFF;
            s.hist.push_back(x);
        }
    };
    fill(2 * 24 * 60, 92);  // only 2 days of history
    TEST_ASSERT_EQUAL(0, int(s.run(1, "battery-not-full").size()));
    fill(3 * 24 * 60 + 30, 92);
    auto c = s.run(1, "battery-not-full");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_EQUAL_STRING("Battery hasn't been full in 3 days (best 92 %)", c[0].text.c_str());
    s.hist[0].batterySoc = 100;
    c = s.run(1, "battery-not-full");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL_STRING("Battery full again", c[0].text.c_str());
}

// Starlink on for a whole day (known in the history throughout, short gaps allowed).
void test_starlink_on_long() {
    Sim s;
    s.now = 2 * kDay;
    s.hist.clear();
    for (int m = 0; m < 24 * 60 + 10; m++) {
        Sample x{};
        x.upMin = int32_t(s.now / kMinute) - m;
        x.batterySoc = kUnknown;
        x.dishState = (m % 50 < 3) ? 0xFF : 1;  // a 3-minute gap every 50 min: still "on"
        s.hist.push_back(x);
    }
    TEST_ASSERT_EQUAL(1, int(s.run(1, "starlink-on-long").size()));
    for (int m = 600; m < 620; m++) s.hist[size_t(m)].dishState = 0xFF;  // off for 20 min, 10 h ago
    auto c = s.run(1, "starlink-on-long");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
}

// Van cold, from a heater in Celsius too.
void test_van_cold_any_unit() {
    Sim s;
    juno::velit::Status h;
    h.fahrenheit = false;
    s.v.heater = h;
    juno::velit::Sensors sensors;
    sensors.roomTemp = 2;  // 35.6 °F
    s.v.heaterSensors = sensors;
    auto c = s.run(11, "van-cold");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_EQUAL_STRING("Van cold: 36 °F inside", c[0].text.c_str());
}

// A restart or a power cut: what was on stays on, with its id, until its own device says otherwise.
void test_a_restart_ends_nothing() {
    Sim s;
    s.epoch0 = 1'800'000'000;
    s.battery(24);
    s.v.fridgeAt = s.now;
    juno::velit::Status h;
    h.fault = 5;
    s.v.heater = h;
    s.v.signInEnded = true;
    s.v.propaneTrustedMM = 50;
    s.run(40, "");
    const auto before = s.t.active();
    TEST_ASSERT_EQUAL(6, int(before.size()));  // battery low, heater, fridge silent, propane, sign-in, battery silent

    Sim r("power on", "", s.t.saved(), "b");
    TEST_ASSERT_EQUAL(0, int(r.run(120, "battery-low").size()));  // nothing heard, for 2 hours
    TEST_ASSERT_EQUAL(int(before.size()), int(r.t.active().size()));
    for (size_t i = 0; i < before.size(); i++) {
        TEST_ASSERT_EQUAL_STRING(before[i].id.c_str(), r.t.active()[i].id.c_str());
        TEST_ASSERT_EQUAL_UINT32(before[i].since, r.t.active()[i].since);
    }
    r.battery(27);  // between the starting and the ending limit: still low
    r.v.fridgeAt = r.now;
    r.v.heater = juno::velit::Status{};
    r.v.usageAt = r.now;
    auto c = r.step(5 * kSecond);
    std::set<std::string> ended;
    for (const auto& x : c)
        if (x.type == Type::cleared) ended.insert(x.kind->key);
    TEST_ASSERT_TRUE(
        (ended == std::set<std::string>{"heater-fault", "silent-battery", "silent-fridge", "starlink-sign-in"}));
    r.battery(31);
    c = r.run(1, "battery-low");
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL_STRING(before[0].id.c_str(), c[0].id.c_str());
}

// Reminders count from when it began, through restarts, with or without the time. After days off, one, not three.
void test_reminders_through_a_restart() {
    Sim s;
    s.epoch0 = 1'800'000'000;
    s.v.propaneTrustedMM = 50;
    TEST_ASSERT_EQUAL(2, int(s.run(24 * 60 + 5, "propane-low").size()));
    const std::string saved = s.t.saved();

    Sim soon("power on", "", saved, "b");
    soon.epoch0 = s.epoch0 + uint32_t(s.now / kSecond);
    soon.v.propaneTrustedMM = 50;
    TEST_ASSERT_EQUAL(0, int(soon.run(23 * 60, "propane-low").size()));
    TEST_ASSERT_EQUAL(1, int(soon.run(60, "propane-low").size()));

    Sim later("power on", "", saved, "c");
    later.epoch0 = s.epoch0 + uint32_t((4 * kDay + 2 * kHour) / kSecond);
    later.v.propaneTrustedMM = 50;
    TEST_ASSERT_EQUAL(1, int(later.run(60, "propane-low").size()));

    Sim noTime("power on", "", saved, "d");
    noTime.v.propaneTrustedMM = 50;
    TEST_ASSERT_EQUAL(0, int(noTime.run(23 * 60, "propane-low").size()));
    TEST_ASSERT_EQUAL(1, int(noTime.run(65, "propane-low").size()));
}

// What the server gets: everything on, and what's over until it says it has it, through a power cut.
void test_the_list_for_the_server() {
    Sim s("watchdog");
    s.battery(24);
    s.run(6, "");
    s.epoch0 = 1'800'000'000;  // it learns the time after they began
    s.step(5 * kSecond);
    JsonDocument d = s.list();
    TEST_ASSERT_EQUAL(1, int(d["on"].size()));
    TEST_ASSERT_EQUAL_STRING("a.2", d["on"][0]["id"]);
    TEST_ASSERT_EQUAL_STRING("battery-low", d["on"][0]["key"]);
    TEST_ASSERT_EQUAL_UINT32(s.epoch0 + 7 * 60, d["on"][0]["since"].as<uint32_t>());
    TEST_ASSERT_TRUE(d["on"][0]["late"].isNull());
    TEST_ASSERT_EQUAL_STRING("a.1", d["happened"][0]["id"]);
    TEST_ASSERT_EQUAL_STRING("hub-crash", d["happened"][0]["key"]);
    s.run(15, "");
    TEST_ASSERT_EQUAL_STRING("then", s.list()["on"][0]["late"]);  // over 10 min ago, and the server hasn't heard
    const uint32_t v = s.t.version();
    s.t.sent();
    TEST_ASSERT_TRUE(s.list()["on"][0]["late"].isNull());
    TEST_ASSERT_EQUAL_UINT32(v, s.t.version());  // nothing new to say
    s.battery(23);
    s.run(5, "");
    TEST_ASSERT_EQUAL_UINT32(v, s.t.version());  // nor for a reading alone
    s.battery(40);
    s.run(1, "");
    TEST_ASSERT_GREATER_THAN(v, s.t.version());

    Sim r("power on", "", s.t.saved(), "b");
    d = r.list();
    TEST_ASSERT_EQUAL(0, int(d["on"].size()));
    TEST_ASSERT_EQUAL_STRING("a.2", d["over"][0]["id"]);
    TEST_ASSERT_EQUAL_STRING("Battery back to 40 %", d["over"][0]["text"]);
    TEST_ASSERT_EQUAL_STRING("a.1", d["happened"][0]["id"]);
    r.t.had({"a.1", "a.2"});
    TEST_ASSERT_TRUE(r.list()["over"].size() == 0 && r.list()["happened"].size() == 0);
    TEST_ASSERT_TRUE(r.t.toSave());
    TEST_ASSERT_FALSE(r.t.toSave());
}

// Came and went while offline: the server never hears of it, and nothing is saved about it.
void test_came_and_went_while_offline() {
    Sim s;
    s.battery(24);
    s.run(6, "");
    s.battery(40);
    const auto c = s.run(1, "battery-low");
    TEST_ASSERT_FALSE(c[0].toServer);
    TEST_ASSERT_EQUAL(0, int(s.list()["over"].size()));
    TEST_ASSERT_EQUAL_STRING("{}", s.t.saved().c_str());
}

// Everything at once fits the flash there is, however long the hub is offline.
void test_what_is_saved_stays_small() {
    Sim s("watchdog");
    s.epoch0 = 1'800'000'000;
    for (int round = 0; round < 30; round++) {
        for (const auto& k : s.t.kinds())
            if (!k.instant || round < 10) s.t.force(k.key, true);
        s.step(5 * kSecond);
        s.t.sent();
        if (round == 29) break;
        for (const auto& k : s.t.kinds())
            if (!k.instant) s.t.force(k.key, false);
        s.step(5 * kSecond);
    }
    TEST_ASSERT_EQUAL(17, int(s.t.active().size()));
    TEST_ASSERT_EQUAL(12, int(s.list()["over"].size()));
    TEST_ASSERT_LESS_THAN(6000, int(s.t.saved().size()));
}

// A phone in range while the server is out of reach: shown once, updated at its end, and nothing the server sends itself.
void test_for_a_phone_in_range() {
    Sim s;
    ShownById phone;
    s.battery(24);
    s.run(6, "");
    auto c = s.t.forPhone(phone, false);
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::started);
    TEST_ASSERT_EQUAL(0, int(s.t.forPhone(phone, false).size()));
    ShownById another;
    TEST_ASSERT_EQUAL(0, int(s.t.forPhone(another, true).size()));  // the server is there: it sends it

    s.battery(40);  // over before the server heard of it: only the phone that was shown it is told
    s.run(1, "");
    TEST_ASSERT_EQUAL(0, int(s.t.forPhone(another, false).size()));
    c = s.t.forPhone(phone, true);
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL(0, int(s.t.forPhone(phone, false).size()));

    s.battery(24);  // the server heard of this one, and then went out of reach
    s.run(6, "");
    s.t.sent();
    TEST_ASSERT_EQUAL(0, int(s.t.forPhone(phone, false).size()));
    s.battery(40);
    s.run(1, "");
    c = s.t.forPhone(phone, false);
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
    s.t.had({c[0].id});
    s.t.forPhone(phone, false);
    TEST_ASSERT_EQUAL(0, int(phone.count(c[0].id)));  // nothing is kept about what's long over
}

// A test that's let go ends even if its device hasn't been heard; one of a crash happens once.
void test_letting_a_test_go() {
    Sim s;
    s.t.force("silent-fridge", true);
    s.t.force("hub-crash", true);
    auto c = s.step(5 * kSecond);
    TEST_ASSERT_EQUAL(2, int(c.size()));
    TEST_ASSERT_EQUAL(0, int(s.step(5 * kSecond).size()));
    s.t.release("silent-fridge");
    c = s.step(5 * kSecond);
    TEST_ASSERT_TRUE(c.size() == 1 && c[0].type == Type::cleared);
}

// The catalogue: every notification in the PRD, keys unique, levels as agreed.
void test_catalogue() {
    Sim s;
    std::set<std::string> keys;
    for (const auto& k : s.t.kinds()) TEST_ASSERT_TRUE_MESSAGE(keys.insert(k.key).second, k.key.c_str());
    TEST_ASSERT_EQUAL(18, int(keys.size()));
    auto level = [&](const char* key) {
        for (const auto& k : s.t.kinds())
            if (k.key == key) return k.level;
        TEST_FAIL_MESSAGE(key);
        return NotifyLevel::normal;
    };
    TEST_ASSERT_TRUE(level("heater-co") == NotifyLevel::timeSensitive);
    TEST_ASSERT_TRUE(level("heater-fault") == NotifyLevel::timeSensitive);
    TEST_ASSERT_TRUE(level("battery-critical") == NotifyLevel::timeSensitive);
    TEST_ASSERT_TRUE(level("battery-low") == NotifyLevel::timeSensitive);
    TEST_ASSERT_TRUE(level("fridge-warm") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("propane-low") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("air-bad") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("battery-not-full") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("starlink-on-long") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("van-cold") == NotifyLevel::normal);
    TEST_ASSERT_TRUE(level("silent-fridge") == NotifyLevel::silent);
    TEST_ASSERT_TRUE(level("hub-crash") == NotifyLevel::silent);
    // Every entry has its place in the settings: a group, its title and its own name; groups contiguous
    // (listed in catalogue order), and cold van under Air, Starlink as Space Beam.
    std::vector<std::string> groups;
    for (const auto& k : s.t.kinds()) {
        TEST_ASSERT_FALSE_MESSAGE(k.group.empty() || k.groupTitle.empty() || k.name.empty(), k.key.c_str());
        if (groups.empty() || groups.back() != k.group) {
            TEST_ASSERT_TRUE_MESSAGE(std::find(groups.begin(), groups.end(), k.group) == groups.end(), k.group.c_str());
            groups.push_back(k.group);
        }
    }
    TEST_ASSERT_EQUAL(9, int(groups.size()));
    for (const auto& k : s.t.kinds()) {
        if (k.key == "van-cold") TEST_ASSERT_EQUAL_STRING("air", k.group.c_str());
        if (k.key == "starlink-on-long") TEST_ASSERT_EQUAL_STRING("Space Beam", k.groupTitle.c_str());
    }
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_threshold_starts_once_and_clears);
    RUN_TEST(test_unknown_reading_keeps_state);
    RUN_TEST(test_reminder_every_day);
    RUN_TEST(test_silent_device);
    RUN_TEST(test_heater_faults);
    RUN_TEST(test_crash_once);
    RUN_TEST(test_crash_names_the_report);
    RUN_TEST(test_force_and_release);
    RUN_TEST(test_battery_not_full_in_3_days);
    RUN_TEST(test_starlink_on_long);
    RUN_TEST(test_van_cold_any_unit);
    RUN_TEST(test_a_restart_ends_nothing);
    RUN_TEST(test_reminders_through_a_restart);
    RUN_TEST(test_the_list_for_the_server);
    RUN_TEST(test_came_and_went_while_offline);
    RUN_TEST(test_what_is_saved_stays_small);
    RUN_TEST(test_for_a_phone_in_range);
    RUN_TEST(test_letting_a_test_go);
    RUN_TEST(test_catalogue);
    return UNITY_END();
}
