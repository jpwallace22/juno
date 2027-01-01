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
#include "problem_catalog.h"
#include "problems.h"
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
    TEST_ASSERT_NOT_EQUAL(kUnknown, later.batterySoc);                             // battery stale only after 5 min
    Sample much = takeSample(van.v, kMinute + 2 * kHour);
    TEST_ASSERT_EQUAL(kUnknown, much.batterySoc);
    TEST_ASSERT_EQUAL(0xFF, much.heaterState);
}

void test_history_records_the_chargers_state() {
    VanState v;
    v.solar = juno::victron::Solar{};
    v.solarAt = kMinute;
    TEST_ASSERT_EQUAL(0xFF, takeSample(v, 2 * kMinute).chargerState);  // heard, but it didn't say
    v.solar->chargeState = 3;
    TEST_ASSERT_EQUAL(3, takeSample(v, 2 * kMinute).chargerState);
    v.solar->chargeState = 0;  // off is a reading, not a gap
    TEST_ASSERT_EQUAL(0, takeSample(v, 2 * kMinute).chargerState);
    TEST_ASSERT_EQUAL(0xFF, takeSample(v, 4 * kMinute).chargerState);  // stale after 2 min
}

void test_history_records_space_beams_watts() {
    VanState v;
    v.dish = juno::starlink::Summary{};
    v.dishAt = v.dishWattsAt = kMinute;
    TEST_ASSERT_EQUAL(kUnknown, takeSample(v, 2 * kMinute).dishDeciW);  // heard, with no watts
    v.dish->powerNowW = 31, v.dish->powerAvgW = 24.34;
    TEST_ASSERT_EQUAL(243, takeSample(v, 2 * kMinute).dishDeciW);  // the average, not the last few seconds
    // It answers every minute, but its watts can't be read any more: the old ones don't go on forever.
    v.dishAt = 21 * kMinute;
    TEST_ASSERT_EQUAL(243, takeSample(v, 21 * kMinute).dishDeciW);
    v.dishAt = 22 * kMinute;
    const Sample s = takeSample(v, 22 * kMinute);
    TEST_ASSERT_EQUAL(kUnknown, s.dishDeciW);
    TEST_ASSERT_NOT_EQUAL(0xFF, s.dishState);
    // Off: nothing at once.
    v.dishWattsAt = 22 * kMinute;
    v.dish.reset(), v.dishAt = 0;
    TEST_ASSERT_EQUAL(kUnknown, takeSample(v, 22 * kMinute).dishDeciW);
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
    TEST_ASSERT_EQUAL(1, losts);  // dropped once when Starlink went off
    TEST_ASSERT_EQUAL(2, joins);  // and joined twice
    TEST_ASSERT_TRUE(joinedAt > cameBack && joinedAt - cameBack <= kMinute + 2 * kSecond);
    // About one quick scan a minute while off (~7 days + 2 h), never more.
    const int minutesOff = int((on1 + (on2 - off1)) / kMinute);
    TEST_ASSERT_INT_WITHIN(3, minutesOff, scans);
}

// The search runs in the background: the machine asks for one, and waits for its answer.
void test_wifi_search_takes_a_while() {
    using A = WifiMachine::Action;
    WifiMachine w;
    TEST_ASSERT_TRUE(w.tick(0, false) == A::scan);
    for (Millis t = 20; t < 3 * kSecond; t += 20) TEST_ASSERT_TRUE(w.tick(t, false) == A::none);
    TEST_ASSERT_TRUE(w.scanned(true, 3 * kSecond) == A::join);
    // The 20 s to join count from the answer, not from the start of the search.
    TEST_ASSERT_TRUE(w.tick(22 * kSecond, false) == A::none);
    TEST_ASSERT_TRUE(w.tick(23 * kSecond, false) == A::radioOff);
}

// After a restart nothing is known until the first search or join has ended: Space Beam isn't "Offline" meanwhile.
void test_wifi_has_no_answer_until_the_first_search_ends() {
    WifiMachine there;
    TEST_ASSERT_FALSE(there.answered());
    there.tick(0, false);
    TEST_ASSERT_FALSE(there.answered());  // searching
    there.scanned(true, 8 * kSecond);
    there.tick(9 * kSecond, false);
    TEST_ASSERT_FALSE(there.answered());  // joining
    there.tick(10 * kSecond, true);
    TEST_ASSERT_TRUE(there.answered());
    there.tick(20 * kSecond, false), there.tick(30 * kSecond, false);
    TEST_ASSERT_TRUE(there.state() == WifiMachine::State::off && there.answered());  // gone: known, and stays so

    WifiMachine notThere;
    notThere.tick(0, false), notThere.scanned(false, 2 * kSecond);
    TEST_ASSERT_TRUE(notThere.answered());

    WifiMachine cantJoin;
    cantJoin.tick(0, false), cantJoin.scanned(true, 2 * kSecond), cantJoin.tick(22 * kSecond, false);
    TEST_ASSERT_TRUE(cantJoin.answered());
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
    DeviceTable t(
        {"aa:00:00:00:00:01", "aa:00:00:00:00:02", "aa:00:00:00:00:03", "aa:00:00:00:00:04", "aa:00:00:00:00:05"});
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
    TEST_ASSERT_TRUE(liveBytes <= before);                  // nothing kept from the strangers
}

// ---- 7. Two months of everything together, past millis()'s 49.7-day wrap: memory stays flat.
void test_two_months_memory_stays_flat() {
    std::vector<Sample> hist(kHistoryCapacity);
    Ring<Sample> historyRing;
    historyRing.attach(hist.data(), hist.size());
    ProblemTracker problems;  // the notifications' checks, as the hub runs them
    addProblemCatalog(problems, "power on");
    problems.begin("a", "");
    size_t started = 0;
    WifiMachine wifi;
    MinuteClock minute;
    DeviceTable table({"aa:00:00:00:00:01", "aa:00:00:00:00:02"});
    SimVan van;
    bool linkUp = false;

    long long baseline = -1, baselineBlocks = -1;
    for (Millis t = 5 * kSecond; t <= 60 * kDay; t += 5 * kSecond) {
        const bool starlinkOn = (t / (6 * kHour)) % 2 == 1;  // on and off every 6 hours
        const int soc = 20 + int((t / kHour) % 80);          // drifts through "low" every few days
        const bool fridgeHeard = (t / kDay) % 10 != 3;       // the fridge sensor drops out on some days
        van.readings(t, fridgeHeard, soc);
        van.v.heater->machineState = int((t / (90 * kMinute)) % 2);  // heater cycling
        if (minute.due(t)) {
            historyRing.push(takeSample(van.v, t));
            HistoryView h{[&](size_t i, Sample& s) { return historyRing.at(i, s); }, historyRing.count(),
                          int32_t(t / kMinute)};
            for (const auto& c : problems.update({van.v, t, PropaneTank{}, h}))
                started += c.type == ProblemChange::Type::started;
        }
        table.record("aa:00:00:00:00:01", "battery", "R-12", "99 %  13.6 V", -70, t);

        if (!starlinkOn) linkUp = false;
        auto a = wifi.tick(t, linkUp);
        if (a == WifiMachine::Action::scan) a = wifi.scanned(starlinkOn, t);
        if (a == WifiMachine::Action::join) linkUp = starlinkOn;

        // The baseline once every pattern above has happened (the fridge drops out on day 3, the battery
        // passes "low" every few days): each problem keeps its wording in a buffer that grows to its
        // longest text once, then is reused.
        if (baseline < 0 && t >= 14 * kDay) baseline = liveBytes, baselineBlocks = liveBlocks;
    }
    printf("memory in use: day 14 %lld bytes / %lld blocks, day 60 %lld bytes / %lld blocks\n", baseline,
           baselineBlocks, liveBytes.load(), liveBlocks.load());
    TEST_ASSERT_TRUE(baseline > 0);
    // Not to the byte: the last few problems are kept with their wording, so it moves with which ones those are. Anything
    // kept at each problem or each minute would be far past this.
    TEST_ASSERT_INT64_WITHIN_MESSAGE(256, baseline, liveBytes.load(), "bytes in use grew between day 14 and day 60");
    TEST_ASSERT_INT64_WITHIN_MESSAGE(4, baselineBlocks, liveBlocks.load(),
                                     "allocations grew between day 14 and day 60");

    // Past the 49.7-day point where a 32-bit millis() wraps, times still count up correctly.
    Sample newest;
    historyRing.at(0, newest);
    TEST_ASSERT_EQUAL_UINT32(uint32_t(60 * kDay / kMinute), newest.upMin);
    TEST_ASSERT_TRUE(started > 20);  // the checks really fired along the way
}

// After a restart the server's rows go ahead of the new ones, in order; overlap and overflow handled.
void test_restore_older_history() {
    std::vector<Sample> storage(10), scratch(10);
    Ring<Sample> ring;
    ring.attach(storage.data(), storage.size());
    auto sample = [](int32_t m) {
        Sample s{};
        s.upMin = m;
        s.batterySoc = int16_t(m);
        return s;
    };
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
    RUN_TEST(test_history_records_the_chargers_state);
    RUN_TEST(test_history_records_space_beams_watts);
    RUN_TEST(test_wifi_starlink_off_for_a_week_then_on);
    RUN_TEST(test_wifi_search_takes_a_while);
    RUN_TEST(test_wifi_has_no_answer_until_the_first_search_ends);
    RUN_TEST(test_wifi_join_failure_retries_next_minute);
    RUN_TEST(test_device_table_ignores_other_devices);
    RUN_TEST(test_two_months_memory_stays_flat);
    RUN_TEST(test_restore_older_history);
    return UNITY_END();
}
