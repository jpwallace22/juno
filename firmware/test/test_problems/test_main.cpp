// Problems (docs/NOTIFICATIONS-PLAN.md §1): start to clear, never twice, in simulated time.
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
    explicit Sim(const char* reset = "power on", const char* crash = "") { addProblemCatalog(t, reset, crash); }

    std::vector<ProblemChange> step(Millis dt = 0) {
        now += dt;
        HistoryView h{[this](size_t i, Sample& s) { return i < hist.size() ? (s = hist[i], true) : false; },
                      hist.size(), int32_t(now / kMinute)};
        return t.update({v, now, PropaneTank{}, h});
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
    const uint32_t episode = c[0].episode;
    s.battery(27);  // above 25 but below the clear line: still low
    TEST_ASSERT_EQUAL(0, int(s.run(30, "battery-low").size()));
    s.battery(30);
    c = s.run(1, "battery-low");
    TEST_ASSERT_EQUAL(1, int(c.size()));
    TEST_ASSERT_TRUE(c[0].type == Type::cleared);
    TEST_ASSERT_EQUAL(episode, c[0].episode);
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
    TEST_ASSERT_EQUAL(c[0].episode, c[2].episode);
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

// Offline catch-up: an episode that came and went while unsent isn't sent; one still active is; a clear
// whose start was already sent is.
void test_catch_up() {
    using T = Type;
    const auto send = catchUp({{1, T::started}, {2, T::started}, {1, T::cleared}, {3, T::cleared}, {2, T::reminder}});
    TEST_ASSERT_FALSE(send[0]);  // episode 1 started ...
    TEST_ASSERT_TRUE(send[1]);   // episode 2 still active
    TEST_ASSERT_FALSE(send[2]);  // ... and cleared while offline
    TEST_ASSERT_TRUE(send[3]);   // episode 3's start went out earlier: its clear goes
    TEST_ASSERT_TRUE(send[4]);
}

// The catalogue: every notification in the PRD, keys unique, levels as agreed.
void test_catalogue() {
    Sim s;
    std::set<std::string> keys;
    for (const auto& k : s.t.kinds()) TEST_ASSERT_TRUE_MESSAGE(keys.insert(k.key).second, k.key.c_str());
    TEST_ASSERT_EQUAL(17, int(keys.size()));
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
    RUN_TEST(test_catch_up);
    RUN_TEST(test_catalogue);
    return UNITY_END();
}
