// Keeping the history, log and clock through a restart (lib/core kept.h): headers that prove themselves,
// rings taken over as they were, and anything that doesn't add up dropped.
#include <unity.h>

#include <vector>

#include "kept.h"

using namespace hub;

void setUp() {}
void tearDown() {}

constexpr uint32_t kMagic = 0x4A554E4F;  // any fixed number

struct Entry {
    int32_t key;
};

void test_ring_header_proves_itself() {
    KeptRing k;
    k.capacity = 8, k.head = 3, k.filled = 5, k.sentUpTo = 2;
    TEST_ASSERT_FALSE(valid(k, kMagic, 8));  // never sealed: what a power cut leaves
    seal(k, kMagic);
    TEST_ASSERT_TRUE(valid(k, kMagic, 8));
    TEST_ASSERT_FALSE(valid(k, kMagic, 16));     // a different capacity: a different layout
    TEST_ASSERT_FALSE(valid(k, kMagic + 1, 8));  // someone else's memory
    KeptRing bad = k;
    bad.head = 4;  // changed without resealing (a crash mid-write)
    TEST_ASSERT_FALSE(valid(bad, kMagic, 8));
    bad = k;
    bad.layout = kKeptLayout + 1;
    bad.check = keptCheck(bad);
    TEST_ASSERT_FALSE(valid(bad, kMagic, 8));  // an older or newer firmware's layout
}

// The ring carries on where it was: same entries, same order, and new ones go after them.
void test_adopt_carries_on() {
    std::vector<Entry> storage(4);
    Ring<Entry> before;
    before.attach(storage.data(), 4);
    for (int i = 1; i <= 6; i++) before.push({i});  // wrapped: holds 3, 4, 5, 6
    KeptRing k;
    k.capacity = 4, k.head = uint32_t(before.head()), k.filled = uint32_t(before.count());
    seal(k, kMagic);

    Ring<Entry> after;
    TEST_ASSERT_EQUAL(4, adoptKept(after, storage.data(), k, [](const Entry& e) { return e.key; }));
    Entry e;
    after.at(0, e);
    TEST_ASSERT_EQUAL(6, e.key);
    after.at(3, e);
    TEST_ASSERT_EQUAL(3, e.key);
    after.push({7});
    after.at(0, e);
    TEST_ASSERT_EQUAL(7, e.key);
    after.at(3, e);
    TEST_ASSERT_EQUAL(4, e.key);
}

// Entries out of order mean the memory isn't what was written: drop it all.
void test_adopt_drops_scrambled() {
    std::vector<Entry> storage = {{1}, {2}, {9}, {4}};
    KeptRing k;
    k.capacity = 4, k.head = 0, k.filled = 4;
    seal(k, kMagic);
    Ring<Entry> r;
    TEST_ASSERT_EQUAL(0, adoptKept(r, storage.data(), k, [](const Entry& e) { return e.key; }));
    TEST_ASSERT_EQUAL(0, r.count());
}

// Shifting kept times back by the last boot's length: the newest becomes "just before this boot".
void test_shift_times() {
    std::vector<Entry> storage(4);
    Ring<Entry> r;
    r.attach(storage.data(), 4);
    for (int m : {598, 599, 600}) r.push({m});
    r.forEach([](Entry& e) { e.key -= 601; });
    Entry e;
    r.at(0, e);
    TEST_ASSERT_EQUAL(-1, e.key);
    r.at(2, e);
    TEST_ASSERT_EQUAL(-3, e.key);
}

// The clock comes back a second or two from right, not minutes; never from a header that isn't sound.
void test_clock() {
    KeptClock c;
    c.epoch = 1'797'800'000, c.uptimeS = 36'000;
    TEST_ASSERT_EQUAL(0, restoredEpoch(c, kMagic, 3.2));  // not sealed
    seal(c, kMagic);
    TEST_ASSERT_EQUAL(1'797'800'004, restoredEpoch(c, kMagic, 3.2));
    KeptClock never = c;
    never.epoch = 5;  // the hub never knew the time
    seal(never, kMagic);
    TEST_ASSERT_EQUAL(0, restoredEpoch(never, kMagic, 3.2));
    KeptClock torn = c;
    torn.epoch += 60;  // half-written
    TEST_ASSERT_EQUAL(0, restoredEpoch(torn, kMagic, 3.2));
}

// The fail-safe: kept data that crashed the hub as it started would crash it every time. Two unplanned
// restarts that restored, in a row, and the next one starts fresh; running 5 minutes resets the count.
void test_fail_safe() {
    KeptBoot b;
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 600) == KeepVerdict::restore);   // crash 1
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 20) == KeepVerdict::restore);    // crash 2
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 20) == KeepVerdict::failSafe);   // crash 3: fresh
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 20) == KeepVerdict::failSafe);   // still, until settled
    keepSettled(b, kMagic);
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 900) == KeepVerdict::restore);
    // Planned restarts (updates) never count.
    for (int i = 0; i < 5; i++) TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, false, 30) == KeepVerdict::restore);
}

void test_verdicts() {
    KeptBoot b;
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, true, false, 600) == KeepVerdict::powerCut);
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, false, false, false, 600) == KeepVerdict::switchedOff);
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, false, -1) == KeepVerdict::fresh);
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, false, 90LL * 24 * 3600) == KeepVerdict::implausible);
    // A power cut resets the count too (the RTC memory holding it is gone).
    keepAtBoot(b, kMagic, true, false, true, 20), keepAtBoot(b, kMagic, true, false, true, 20);
    keepAtBoot(b, kMagic, true, true, false, -1);
    TEST_ASSERT_TRUE(keepAtBoot(b, kMagic, true, false, true, 20) == KeepVerdict::restore);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_ring_header_proves_itself);
    RUN_TEST(test_adopt_carries_on);
    RUN_TEST(test_adopt_drops_scrambled);
    RUN_TEST(test_shift_times);
    RUN_TEST(test_clock);
    RUN_TEST(test_fail_safe);
    RUN_TEST(test_verdicts);
    return UNITY_END();
}
