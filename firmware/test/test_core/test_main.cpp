// Long-running behaviour of the hub, tested with a simulated clock: weeks and months run in seconds.
// A counting allocator fails a test if memory still in use grows while the simulation runs.
#include <unity.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <string>
#include <vector>

#include "device_table.h"
#include "ring.h"
#include "rules_engine.h"
#include "sample.h"
#include "wifi_machine.h"

using namespace hub;

// ---- Counting allocator: bytes and blocks currently allocated by anything in this test program.
static std::atomic<long long> liveBytes{0}, liveBlocks{0};
static void* countedAlloc(size_t n) {
    auto* p = static_cast<size_t*>(std::malloc(n + 16));
    if (!p) throw std::bad_alloc();
    p[0] = n;
    liveBytes += static_cast<long long>(n);
    liveBlocks++;
    return reinterpret_cast<char*>(p) + 16;
}
static void countedFree(void* q) {
    if (!q) return;
    auto* p = reinterpret_cast<size_t*>(static_cast<char*>(q) - 16);
    liveBytes -= static_cast<long long>(p[0]);
    liveBlocks--;
    std::free(p);
}
void* operator new(size_t n) { return countedAlloc(n); }
void* operator new[](size_t n) { return countedAlloc(n); }
void operator delete(void* p) noexcept { countedFree(p); }
void operator delete[](void* p) noexcept { countedFree(p); }
void operator delete(void* p, size_t) noexcept { countedFree(p); }
void operator delete[](void* p, size_t) noexcept { countedFree(p); }

void setUp() {}
void tearDown() {}

// ---- A simulated van: readings that change over time, like the real devices.
struct SimVan {
    VanState v;
    std::mt19937 rng{42};

    void readings(Millis now, bool fridgeHeard = true, int soc = 80) {
        juno::redodo::Reading b;
        b.socPercent = soc;
        b.volts = 13.2 + (rng() % 50) / 100.0;
        b.amps = -5 + (rng() % 200) / 10.0;
        v.battery = b, v.batteryAt = now;

        juno::victron::Solar s;
        s.pvW = int(rng() % 300);
        s.yieldWh = int(rng() % 2000);
        v.solar = s, v.solarAt = now;

        juno::velit::Status h;
        h.machineState = 0;
        h.thermostatMode = true;
        h.setTemp = 67;
        h.fahrenheit = true;
        v.heater = h, v.heaterAt = now;

        v.propaneTrustedMM = 130, v.propaneTrustedAt = now, v.propaneAt = now;

        if (fridgeHeard) {
            juno::bthome::Reading f;
            f.temperatureC = 2.0 + (rng() % 30) / 10.0;
            v.fridge = f, v.fridgeAt = now;
        }
    }
};

// ---- 1. History keeps exactly the last 7 days, in order, with no gaps or repeats.
void test_history_keeps_last_seven_days() {
    std::vector<Sample> storage(kHistoryCapacity);
    Ring<Sample> ring;
    ring.attach(storage.data(), storage.size());
    MinuteClock minute;
    SimVan van;

    const Millis end = 30 * kDay;
    for (Millis now = 10 * kSecond; now <= end; now += 10 * kSecond) {  // the hub's loop, every 10 s here
        van.readings(now);
        if (minute.due(now)) ring.push(takeSample(van.v, now));
    }
    TEST_ASSERT_EQUAL(kHistoryCapacity, ring.count());
    Sample newest, oldest;
    TEST_ASSERT_TRUE(ring.at(0, newest));
    TEST_ASSERT_TRUE(ring.at(kHistoryCapacity - 1, oldest));
    TEST_ASSERT_EQUAL_UINT32(uint32_t(end / kMinute), newest.upMin);
    TEST_ASSERT_EQUAL_UINT32(newest.upMin - (kHistoryCapacity - 1), oldest.upMin);
    for (size_t i = 1; i < kHistoryCapacity; i++) {
        Sample a, b;
        ring.at(i - 1, a), ring.at(i, b);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(b.upMin + 1, a.upMin, "one sample per minute, no gaps");
    }
    TEST_ASSERT_FALSE(ring.at(kHistoryCapacity, newest));  // nothing beyond 7 days
}

// ---- 2. Readings that stop are recorded as unknown, not repeated forever.
void test_history_marks_stale_readings_unknown() {
    SimVan van;
    van.readings(kMinute);
    Sample fresh = takeSample(van.v, 2 * kMinute);
    TEST_ASSERT_NOT_EQUAL(kUnknown, fresh.fridgeDeciF);
    Sample later = takeSample(van.v, kMinute + 4 * kMinute);  // fridge 4 min old (stale after 3)
    TEST_ASSERT_EQUAL(kUnknown, later.fridgeDeciF);
    van.v.air = Air{900, 22, 40};
    van.v.airAt = kMinute;
    TEST_ASSERT_EQUAL(900, takeSample(van.v, 2 * kMinute).co2Ppm);
    TEST_ASSERT_EQUAL(kUnknown, takeSample(van.v, kMinute + 3 * kMinute).co2Ppm);  // stale after 2 min
    TEST_ASSERT_NOT_EQUAL(kUnknown, later.batterySoc);  // battery stale only after 5 min
    Sample much = takeSample(van.v, kMinute + 2 * kHour);
    TEST_ASSERT_EQUAL(kUnknown, much.batterySoc);
    TEST_ASSERT_EQUAL(0xFF, much.heaterState);
}

// ---- 3. Alerts: the queue keeps the newest 2,000 and never grows.
void test_event_queue_keeps_newest_2000() {
    std::vector<Event> storage(kEventCapacity);
    Ring<Event> ring;
    ring.attach(storage.data(), storage.size());
    for (uint32_t i = 1; i <= 10'000; i++) {
        Event e{};
        e.id = i;
        ring.push(e);
    }
    TEST_ASSERT_EQUAL(kEventCapacity, ring.count());
    Event newest, oldest;
    ring.at(0, newest), ring.at(kEventCapacity - 1, oldest);
    TEST_ASSERT_EQUAL_UINT32(10'000, newest.id);
    TEST_ASSERT_EQUAL_UINT32(8'001, oldest.id);
}

// ---- 4. Rules fire once on the edge, respect "for N minutes", and re-arm only after clearing.
struct Collected {
    std::vector<std::string> rules, texts;
    std::vector<Level> levels;
};
static RulesEngine engineInto(Collected& c) {
    RulesEngine r;
    r.setSink([&c](const Event& e) {
        c.rules.emplace_back(e.rule);
        c.texts.emplace_back(e.text);
        c.levels.push_back(e.level);
    });
    return r;
}
static int countRule(const Collected& c, const char* rule) {
    int n = 0;
    for (auto& r : c.rules) n += r == rule;
    return n;
}

void test_battery_low_needs_five_minutes_and_hysteresis() {
    Collected c;
    RulesEngine r = engineInto(c);
    SimVan van;
    Millis t = kMinute;
    auto run = [&](int soc, Millis forMs) {
        for (Millis end = t + forMs; t < end; t += 5 * kSecond) van.readings(t, true, soc), r.evaluate(van.v, t);
    };
    run(24, 4 * kMinute);
    TEST_ASSERT_EQUAL(0, countRule(c, "battery-low"));  // not yet 5 minutes
    run(24, 2 * kMinute);
    TEST_ASSERT_EQUAL(1, countRule(c, "battery-low"));
    run(24, 10 * kHour);
    TEST_ASSERT_EQUAL(1, countRule(c, "battery-low"));  // no repeats while it stays low
    run(27, kHour);                                      // above 25 but below the 30 clear point
    run(24, 10 * kMinute);
    TEST_ASSERT_EQUAL(1, countRule(c, "battery-low"));  // still the same low spell
    run(31, kMinute);                                    // cleared
    run(24, 6 * kMinute);
    TEST_ASSERT_EQUAL(2, countRule(c, "battery-low"));  // a new low spell
}

void test_fridge_warm_needs_thirty_minutes() {
    Collected c;
    RulesEngine r = engineInto(c);
    SimVan van;
    auto at = [&](double f, Millis now) {
        van.readings(now);
        van.v.fridge->temperatureC = (f - 32) * 5 / 9;
        r.evaluate(van.v, now);
    };
    Millis t = kMinute;
    for (; t < 29 * kMinute; t += kMinute) at(41, t);
    TEST_ASSERT_EQUAL(0, countRule(c, "fridge-warm"));
    for (; t < 40 * kMinute; t += kMinute) at(41, t);
    TEST_ASSERT_EQUAL(1, countRule(c, "fridge-warm"));
    for (; t < 60 * kMinute; t += kMinute) at(39, t);  // between 38 and 40: not cleared
    for (; t < 100 * kMinute; t += kMinute) at(41, t);
    TEST_ASSERT_EQUAL(1, countRule(c, "fridge-warm"));
}

void test_heater_edges_and_co_is_urgent() {
    Collected c;
    RulesEngine r = engineInto(c);
    SimVan van;
    auto heater = [&](int state, int fault, Millis now) {
        van.readings(now);
        van.v.heater->machineState = state;
        van.v.heater->fault = fault;
        r.evaluate(van.v, now);
    };
    heater(1, 0, kMinute);  // already running at boot: no event
    TEST_ASSERT_EQUAL(0, int(c.rules.size()));
    heater(1, 0, 2 * kMinute);
    heater(0, 0, 3 * kMinute);
    heater(1, 0, 4 * kMinute);
    heater(1, 14, 5 * kMinute);
    heater(1, 14, 6 * kMinute);  // same fault again: no repeat
    TEST_ASSERT_EQUAL(1, countRule(c, "heater-off"));
    TEST_ASSERT_EQUAL(1, countRule(c, "heater-on"));
    TEST_ASSERT_EQUAL(1, countRule(c, "heater-fault"));
    TEST_ASSERT_TRUE(c.levels.back() == Level::urgent);
}

void test_propane_low_once_a_day() {
    Collected c;
    RulesEngine r = engineInto(c);
    SimVan van;
    for (Millis t = kMinute; t < 3 * kDay + kHour; t += kMinute) {
        van.readings(t);
        van.v.propaneTrustedMM = 50;  // ~6 %
        r.evaluate(van.v, t);
    }
    TEST_ASSERT_EQUAL(4, countRule(c, "propane-low"));  // day 0, 1, 2, 3
}

void test_silent_device_warns_once_and_recovers() {
    Collected c;
    RulesEngine r = engineInto(c);
    SimVan van;
    Millis t = kMinute;
    for (; t < 2 * kHour; t += kMinute) van.readings(t, true), r.evaluate(van.v, t);
    for (; t < 10 * kHour; t += kMinute) van.readings(t, false), r.evaluate(van.v, t);  // fridge stops
    TEST_ASSERT_EQUAL(1, countRule(c, "silent-fridge"));
    for (; t < 11 * kHour; t += kMinute) van.readings(t, true), r.evaluate(van.v, t);  // and comes back
    TEST_ASSERT_EQUAL(2, countRule(c, "silent-fridge"));
    TEST_ASSERT_EQUAL_STRING("Fridge sensor back", c.texts.back().c_str());
}

void test_unplanned_restart_is_a_warning() {
    Collected c;
    RulesEngine r = engineInto(c);
    r.restarted("software", kSecond);       // an update
    r.restarted("task watchdog", kSecond);  // it froze
    r.restarted("brownout", kSecond);       // power dipped
    TEST_ASSERT_TRUE(c.levels[0] == Level::info);
    TEST_ASSERT_TRUE(c.levels[1] == Level::warning);
    TEST_ASSERT_TRUE(c.levels[2] == Level::warning);
}

// ---- 5. Wi-Fi: checks once a minute while Starlink is off, rejoins within a minute of it coming back.
void test_wifi_starlink_off_for_a_week_then_on() {
    WifiMachine w;
    bool starlinkOn = false, linkUp = false;
    int scans = 0, joins = 0, losts = 0;
    Millis cameBack = 0, joinedAt = 0;
    const Millis on1 = 2 * kHour, off1 = 3 * kHour, on2 = off1 + 7 * kDay;
    for (Millis t = 0; t < on2 + kHour; t += kSecond) {
        starlinkOn = (t >= on1 && t < off1) || t >= on2;
        if (!starlinkOn) linkUp = false;
        if (t == on2) cameBack = t;
        auto a = w.tick(t, linkUp);
        if (a == WifiMachine::Action::scan) {
            scans++;
            a = w.scanned(starlinkOn, t);
        }
        if (a == WifiMachine::Action::join) joins++, linkUp = starlinkOn;  // the join succeeds next tick
        if (a == WifiMachine::Action::connected && t >= on2 && !joinedAt) joinedAt = t;
        if (a == WifiMachine::Action::lost) losts++;
    }
    TEST_ASSERT_EQUAL(1, losts);                                    // dropped once when Starlink went off
    TEST_ASSERT_EQUAL(2, joins);                                    // and joined twice
    TEST_ASSERT_TRUE(joinedAt > cameBack && joinedAt - cameBack <= kMinute + 2 * kSecond);
    // About one quick scan a minute while off (~7 days + 2 h), never more.
    const int minutesOff = int((on1 + (on2 - off1)) / kMinute);
    TEST_ASSERT_INT_WITHIN(3, minutesOff, scans);
}

void test_wifi_join_failure_retries_next_minute() {
    WifiMachine w;
    int scans = 0;
    for (Millis t = 0; t < 10 * kMinute; t += kSecond) {
        auto a = w.tick(t, false);  // the network is visible but joining never works
        if (a == WifiMachine::Action::scan) scans++, w.scanned(true, t);
    }
    // Each attempt: scan, 20 s of trying, then wait a minute.
    TEST_ASSERT_INT_WITHIN(1, 8, scans);
    TEST_ASSERT_TRUE(w.state() != WifiMachine::State::connected);
}

// ---- 6. The report's device list stays at five, whatever else is nearby.
void test_device_table_ignores_other_devices() {
    DeviceTable t({"aa:00:00:00:00:01", "aa:00:00:00:00:02", "aa:00:00:00:00:03", "aa:00:00:00:00:04",
                   "aa:00:00:00:00:05"});
    const long long before = liveBytes;
    std::mt19937 rng(7);
    char mac[18];
    for (int i = 0; i < 100'000; i++) {  // a campground's worth of strangers, over and over
        std::snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", rng() & 0xFF, rng() & 0xFF, rng() & 0xFF,
                      rng() & 0xFF, rng() & 0xFF, rng() & 0xFF);
        t.record(mac, "propane", "x", "y", -80, Millis(i));
        t.record("aa:00:00:00:00:03", "propane", "Mopeka", std::string(500, 'z'), -60, Millis(i));
    }
    TEST_ASSERT_EQUAL(5, int(t.lines().size()));
    TEST_ASSERT_EQUAL(200, int(t.lines()[2].text.size()));  // long text is capped
    TEST_ASSERT_TRUE(liveBytes <= before);                    // nothing kept from the strangers
}

// ---- 7. Two months of everything together, past millis()'s 49.7-day wrap: memory stays flat.
void test_two_months_memory_stays_flat() {
    std::vector<Sample> hist(kHistoryCapacity);
    std::vector<Event> events(kEventCapacity);
    Ring<Sample> historyRing;
    Ring<Event> eventRing;
    historyRing.attach(hist.data(), hist.size());
    eventRing.attach(events.data(), events.size());
    RulesEngine rules;
    rules.setSink([&](const Event& e) { eventRing.push(e); });
    WifiMachine wifi;
    MinuteClock minute;
    DeviceTable table({"aa:00:00:00:00:01", "aa:00:00:00:00:02"});
    SimVan van;
    bool linkUp = false;

    long long afterDay2 = -1, blocksAfterDay2 = -1;
    for (Millis t = 5 * kSecond; t <= 60 * kDay; t += 5 * kSecond) {
        const bool starlinkOn = (t / (6 * kHour)) % 2 == 1;  // on and off every 6 hours
        const int soc = 20 + int((t / kHour) % 80);           // drifts through "low" every few days
        const bool fridgeHeard = (t / kDay) % 10 != 3;        // the fridge sensor drops out on some days
        van.readings(t, fridgeHeard, soc);
        van.v.heater->machineState = int((t / (90 * kMinute)) % 2);  // heater cycling
        rules.evaluate(van.v, t);
        if (minute.due(t)) historyRing.push(takeSample(van.v, t));
        table.record("aa:00:00:00:00:01", "battery", "R-12", "99 %  13.6 V", -70, t);

        if (!starlinkOn) linkUp = false;
        auto a = wifi.tick(t, linkUp);
        if (a == WifiMachine::Action::scan) a = wifi.scanned(starlinkOn, t);
        if (a == WifiMachine::Action::join) linkUp = starlinkOn;

        if (afterDay2 < 0 && t >= 2 * kDay) afterDay2 = liveBytes, blocksAfterDay2 = liveBlocks;
    }
    printf("memory in use: day 2 %lld bytes / %lld blocks, day 60 %lld bytes / %lld blocks\n", afterDay2,
           blocksAfterDay2, liveBytes.load(), liveBlocks.load());
    TEST_ASSERT_TRUE(afterDay2 > 0);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(afterDay2, liveBytes.load(), "bytes in use grew between day 2 and day 60");
    TEST_ASSERT_EQUAL_INT64_MESSAGE(blocksAfterDay2, liveBlocks.load(), "allocations grew between day 2 and day 60");

    // Past the 49.7-day point where a 32-bit millis() wraps, times still count up correctly.
    Sample newest;
    historyRing.at(0, newest);
    TEST_ASSERT_EQUAL_UINT32(uint32_t(60 * kDay / kMinute), newest.upMin);
    Event e;
    eventRing.at(0, e);
    TEST_ASSERT_TRUE(e.upS > uint32_t(50 * kDay / kSecond));
    TEST_ASSERT_TRUE(eventRing.count() > 100);  // the rules really fired along the way
}

// After a restart the server's rows go ahead of the new ones, in order; overlap and overflow handled.
void test_restore_older_history() {
    std::vector<Sample> storage(10), scratch(10);
    Ring<Sample> ring;
    ring.attach(storage.data(), storage.size());
    auto sample = [](int32_t m) { Sample s{}; s.upMin = m; s.batterySoc = int16_t(m); return s; };
    for (int32_t m = 0; m < 3; m++) ring.push(sample(m));  // since boot: minutes 0, 1, 2
    std::vector<Sample> older;
    for (int32_t m = -12; m <= 0; m++) older.push_back(sample(m));  // from the server: -12 .. 0 (0 overlaps)
    TEST_ASSERT_EQUAL(7, int(restoreOlder(ring, older.data(), older.size(), scratch.data())));  // 7 of 12 fit
    TEST_ASSERT_EQUAL(10, int(ring.count()));
    Sample s;
    for (size_t back = 0; back < 10; back++) {  // newest first: 2, 1, 0, -1 ... -7
        ring.at(back, s);
        TEST_ASSERT_EQUAL(2 - int(back), s.upMin);
    }
    // Nothing held yet: everything restored.
    Ring<Sample> empty;
    empty.attach(storage.data(), storage.size());
    TEST_ASSERT_EQUAL(3, int(restoreOlder(empty, older.data(), 3, scratch.data())));
}

int main() {
    static_assert(sizeof(Millis) == 8, "time must be 64-bit so it never wraps");
    UNITY_BEGIN();
    RUN_TEST(test_history_keeps_last_seven_days);
    RUN_TEST(test_history_marks_stale_readings_unknown);
    RUN_TEST(test_event_queue_keeps_newest_2000);
    RUN_TEST(test_battery_low_needs_five_minutes_and_hysteresis);
    RUN_TEST(test_fridge_warm_needs_thirty_minutes);
    RUN_TEST(test_heater_edges_and_co_is_urgent);
    RUN_TEST(test_propane_low_once_a_day);
    RUN_TEST(test_silent_device_warns_once_and_recovers);
    RUN_TEST(test_unplanned_restart_is_a_warning);
    RUN_TEST(test_wifi_starlink_off_for_a_week_then_on);
    RUN_TEST(test_wifi_join_failure_retries_next_minute);
    RUN_TEST(test_device_table_ignores_other_devices);
    RUN_TEST(test_two_months_memory_stays_flat);
    RUN_TEST(test_restore_older_history);
    return UNITY_END();
}
