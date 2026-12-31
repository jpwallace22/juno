#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

/// The hub's memory over the last 24 hours (docs/HUB.md, "Seeing what happened"): a sample every 15 minutes in
/// a ring kept in the chip's restart-proof memory, so a slow drain shows hours before it could crash
/// anything, and the hours before a crash survive it. Plain logic over a fixed block, tested natively;
/// the hub places the block (RTC_NOINIT) and takes the samples.
namespace hub {

struct MemorySample {
    uint32_t epoch;                        // Unix seconds when taken; 0 if the hub didn't know the time
    uint32_t upMin;                        // that boot's uptime, minutes
    uint16_t freeKB, largestKB, lowestKB;  // internal RAM: free, largest free block, lowest since boot
    uint16_t psramFreeKB, psramLargestKB;
    uint8_t online;  // the server link was up (so this sample's log line reached it)
    uint8_t reserved;
};

constexpr size_t kMemorySamples = 96;  // 24 hours at one every 15 minutes
constexpr uint32_t kMemoryLayout = 1;  // bumped if MemorySample or the size changes

struct MemoryRecord {
    uint32_t magic, layout;
    uint32_t head, count;  // next slot to write; samples held
    MemorySample samples[kMemorySamples];
    uint32_t check;  // over everything above
};

void memoryInit(MemoryRecord& r, uint32_t magic);
/// Sound: the right magic and layout, positions in range, checksum matching (else: a power cut, a first
/// boot, another firmware's layout, or a write cut short).
bool memoryValid(const MemoryRecord& r, uint32_t magic);
void memoryPush(MemoryRecord& r, const MemorySample& s);  // overwrites the oldest when full; reseals
/// The samples since the server link was last up (oldest first): after a crash, the ones whose log lines
/// died with it.
std::vector<MemorySample> memorySinceOnline(const MemoryRecord& r);

/// Less free internal RAM than this is worth a warning: early, while there's still room. In daily use most builds never went below 43 KB, and
/// the one that did (35) had grown by that much unnoticed.
constexpr uint16_t kMemoryFloorKB = 40;

/// Whether the lowest since the start has gone below the floor: true once.
class MemoryFloor {
public:
    bool passed(uint16_t lowestKB) {
        if (said_ || lowestKB >= kMemoryFloorKB) return false;
        return said_ = true;
    }

private:
    bool said_ = false;
};

}  // namespace hub
