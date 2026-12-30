#include "memory_watch.h"

#include <esp_attr.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <ctime>

#include "clock.h"
#include "log.h"
#include "memory_record.h"
#include "uplink.h"
#include "uptime.h"

namespace hub::memwatch {

namespace {
constexpr uint32_t kMagic = 0x4D454D31;  // "MEM1"
constexpr Millis kEvery = 15 * kMinute;
constexpr Millis kFloorEvery = 10 * kSecond;
RTC_NOINIT_ATTR MemoryRecord record;  // survives a restart, not a power cut
Millis lastSample = 0, lastFloor = 0;
MemoryFloor memoryFloor;

uint16_t kb(size_t bytes) { return uint16_t(bytes / 1024); }

MemorySample take() {
    MemorySample s{};
    s.epoch = clock::synced() ? uint32_t(time(nullptr)) : 0;
    s.upMin = uint32_t(nowMs() / kMinute);
    s.freeKB = kb(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    s.largestKB = kb(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    s.lowestKB = kb(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    s.psramFreeKB = kb(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    s.psramLargestKB = kb(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    s.online = uplink::connected();
    return s;
}

/// "internal 87 KB free, largest 47, lowest 75; PSRAM 2150 KB free, largest 1980"
std::string figures(const MemorySample& s) {
    char buf[120];
    snprintf(buf, sizeof buf, "internal %u KB free, largest %u, lowest %u; PSRAM %u KB free, largest %u", s.freeKB,
             s.largestKB, s.lowestKB, s.psramFreeKB, s.psramLargestKB);
    return buf;
}

/// "Mon 04:15, up 13h15m"
std::string when(const MemorySample& s) {
    char clk[24], buf[48];
    clock::format(s.epoch, clk, sizeof clk);
    snprintf(buf, sizeof buf, "%s, up %luh%02lum", clk, (unsigned long)(s.upMin / 60), (unsigned long)(s.upMin % 60));
    return buf;
}
}  // namespace

void begin(bool unplanned) {
    if (!memoryValid(record, kMagic)) {  // a power cut, a first boot, or another layout: start a new record
        memoryInit(record, kMagic);
        return;
    }
    if (!unplanned) return;  // a planned restart: those samples' lines already went out (or will, as logged)
    const auto lost = memorySinceOnline(record);
    if (lost.empty()) return;
    log::warn("memory before the restart: %u sample(s) taken offline", unsigned(lost.size()));
    for (const MemorySample& s : lost)
        log::info("memory before the restart, %s: %s", when(s).c_str(), figures(s).c_str());
}

void poll() {
    const Millis now = nowMs();
    if (now - lastFloor >= kFloorEvery) {  // the lowest is kept by the heap, so nothing is missed in between
        lastFloor = now;
        if (memoryFloor.passed(kb(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL))))
            log::warn("memory: internal RAM has been under %u KB free: %s", kMemoryFloorKB, figures(take()).c_str());
    }
    if (lastSample ? now - lastSample < kEvery : now < kMinute) return;
    lastSample = now;
    const MemorySample s = take();
    memoryPush(record, s);
    log::info("memory: %s", figures(s).c_str());
}

std::string describe() {
    std::string out = "now " + figures(take());
    const uint32_t n = record.count < 8 ? record.count : 8;
    for (uint32_t back = 0; back < n; back++) {
        const MemorySample& s = record.samples[(record.head + kMemorySamples - 1 - back) % kMemorySamples];
        out += "\n  " + when(s) + (s.online ? "" : " (offline)") + ": " + figures(s);
    }
    return out;
}

}  // namespace hub::memwatch
