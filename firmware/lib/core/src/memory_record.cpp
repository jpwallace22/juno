#include "memory_record.h"

namespace hub {

namespace {
// FNV-1a over the header and samples, field by field (no padding in the sum).
uint32_t checksum(const MemoryRecord& r) {
    uint32_t h = 2166136261u;
    auto add = [&](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; i++) h = (h ^ uint8_t(v >> (8 * i))) * 16777619u;
    };
    add(r.magic, 4), add(r.layout, 4), add(r.head, 4), add(r.count, 4);
    for (const MemorySample& s : r.samples) {
        add(s.epoch, 4), add(s.upMin, 4), add(s.freeKB, 2), add(s.largestKB, 2), add(s.lowestKB, 2);
        add(s.psramFreeKB, 2), add(s.psramLargestKB, 2), add(s.online, 1);
    }
    return h;
}
}  // namespace

void memoryInit(MemoryRecord& r, uint32_t magic) {
    r = MemoryRecord{};
    r.magic = magic, r.layout = kMemoryLayout;
    r.check = checksum(r);
}

bool memoryValid(const MemoryRecord& r, uint32_t magic) {
    return r.magic == magic && r.layout == kMemoryLayout && r.head < kMemorySamples && r.count <= kMemorySamples &&
           r.check == checksum(r);
}

void memoryPush(MemoryRecord& r, const MemorySample& s) {
    r.samples[r.head] = s;
    r.head = (r.head + 1) % kMemorySamples;
    if (r.count < kMemorySamples) r.count++;
    r.check = checksum(r);
}

std::vector<MemorySample> memorySinceOnline(const MemoryRecord& r) {
    std::vector<MemorySample> out;  // newest first while collecting
    for (uint32_t back = 0; back < r.count; back++) {
        const MemorySample& s = r.samples[(r.head + kMemorySamples - 1 - back) % kMemorySamples];
        if (s.online) break;
        out.push_back(s);
    }
    return {out.rbegin(), out.rend()};
}

}  // namespace hub
