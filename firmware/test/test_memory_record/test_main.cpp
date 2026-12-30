// The memory record (lib/core memory_record.h): a 24-hour ring that proves itself after a restart, and
// hands back what was taken offline since the server link was last up.
#include <unity.h>

#include "memory_record.h"

using namespace hub;

void setUp() {}
void tearDown() {}

constexpr uint32_t kMagic = 0x4D454D31;

MemorySample at(uint32_t upMin, bool online, uint16_t freeKB = 87) {
    MemorySample s{};
    s.upMin = upMin, s.online = online, s.freeKB = freeKB;
    return s;
}

void test_sound_or_not() {
    static MemoryRecord r;  // static: it's 2 KB
    r.magic = 12345;        // what a power cut leaves
    TEST_ASSERT_FALSE(memoryValid(r, kMagic));
    memoryInit(r, kMagic);
    TEST_ASSERT_TRUE(memoryValid(r, kMagic));
    memoryPush(r, at(15, true));
    TEST_ASSERT_TRUE(memoryValid(r, kMagic));
    r.samples[0].freeKB = 3;  // changed without resealing: a write cut short
    TEST_ASSERT_FALSE(memoryValid(r, kMagic));
    memoryInit(r, kMagic);
    TEST_ASSERT_FALSE(memoryValid(r, kMagic + 1));  // someone else's memory
}

// A day holds 96; the 97th replaces the oldest.
void test_ring_wraps() {
    static MemoryRecord r;
    memoryInit(r, kMagic);
    for (uint32_t i = 1; i <= 100; i++) memoryPush(r, at(i * 15, false));
    TEST_ASSERT_EQUAL(96, r.count);
    const auto all = memorySinceOnline(r);
    TEST_ASSERT_EQUAL(96, all.size());
    TEST_ASSERT_EQUAL(5 * 15, all.front().upMin);  // the oldest four are gone
    TEST_ASSERT_EQUAL(100 * 15, all.back().upMin);
}

// After a crash: only what was taken offline since the link was last up, oldest first.
void test_since_online() {
    static MemoryRecord r;
    memoryInit(r, kMagic);
    memoryPush(r, at(15, true));
    memoryPush(r, at(30, true));
    memoryPush(r, at(45, false, 85));
    memoryPush(r, at(60, false, 81));
    const auto off = memorySinceOnline(r);
    TEST_ASSERT_EQUAL(2, off.size());
    TEST_ASSERT_EQUAL(45, off[0].upMin);
    TEST_ASSERT_EQUAL(81, off[1].freeKB);
    memoryPush(r, at(75, true));
    TEST_ASSERT_EQUAL(0, memorySinceOnline(r).size());
}

// Said once a start, however long it stays low or comes and goes.
void test_the_floor_is_said_once() {
    MemoryFloor f;
    TEST_ASSERT_FALSE(f.passed(kMemoryFloorKB + 20));
    TEST_ASSERT_FALSE(f.passed(kMemoryFloorKB));
    TEST_ASSERT_TRUE(f.passed(kMemoryFloorKB - 1));
    TEST_ASSERT_FALSE(f.passed(kMemoryFloorKB - 1));
    TEST_ASSERT_FALSE(f.passed(3));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_sound_or_not);
    RUN_TEST(test_ring_wraps);
    RUN_TEST(test_since_online);
    RUN_TEST(test_the_floor_is_said_once);
    return UNITY_END();
}
