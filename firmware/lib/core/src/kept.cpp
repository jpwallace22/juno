#include "kept.h"

namespace hub {

namespace {
// FNV-1a over the fields (not the struct bytes: no padding in the sum).
struct Fnv {
    uint32_t h = 2166136261u;
    void add(uint64_t v, int bytes) {
        for (int i = 0; i < bytes; i++) h = (h ^ uint8_t(v >> (8 * i))) * 16777619u;
    }
};
}  // namespace

uint32_t keptCheck(const KeptRing& k) {
    Fnv f;
    f.add(k.magic, 4), f.add(k.layout, 4), f.add(k.capacity, 4), f.add(k.head, 4), f.add(k.filled, 4);
    f.add(k.sentUpTo, 4);
    return f.h;
}

uint32_t keptCheck(const KeptClock& k) {
    Fnv f;
    f.add(k.magic, 4), f.add(k.layout, 4), f.add(uint64_t(k.epoch), 8), f.add(k.uptimeS, 4);
    return f.h;
}

void seal(KeptRing& k, uint32_t magic) {
    k.magic = magic, k.layout = kKeptLayout;
    k.check = keptCheck(k);
}

void seal(KeptClock& k, uint32_t magic) {
    k.magic = magic, k.layout = kKeptLayout;
    k.check = keptCheck(k);
}

bool valid(const KeptRing& k, uint32_t magic, size_t capacity) {
    return k.magic == magic && k.layout == kKeptLayout && k.check == keptCheck(k) && k.capacity == capacity &&
           k.head < capacity && k.filled <= capacity;
}

bool valid(const KeptClock& k, uint32_t magic) {
    return k.magic == magic && k.layout == kKeptLayout && k.check == keptCheck(k);
}

namespace {
uint32_t bootCheck(const KeptBoot& k) {
    Fnv f;
    f.add(k.magic, 4), f.add(k.layout, 4), f.add(k.unplannedRestores, 4);
    return f.h;
}
void sealBoot(KeptBoot& k, uint32_t magic) {
    k.magic = magic, k.layout = kKeptLayout;
    k.check = bootCheck(k);
}
}  // namespace

KeepVerdict keepAtBoot(KeptBoot& boot, uint32_t magic, bool switchedOn, bool powerCut, bool unplanned,
                       int64_t lastBootS) {
    const bool sound = boot.magic == magic && boot.layout == kKeptLayout && boot.check == bootCheck(boot);
    if (!sound || powerCut) boot.unplannedRestores = 0;
    KeepVerdict v;
    if (powerCut) v = KeepVerdict::powerCut;
    else if (!switchedOn) v = KeepVerdict::switchedOff;
    else if (lastBootS < 0) v = KeepVerdict::fresh;
    else if (lastBootS > kMaxBootS) v = KeepVerdict::implausible;
    else if (unplanned && boot.unplannedRestores >= kMaxRestoreCrashes) v = KeepVerdict::failSafe;
    else v = KeepVerdict::restore;
    if (v == KeepVerdict::restore) boot.unplannedRestores = unplanned ? boot.unplannedRestores + 1 : 0;
    sealBoot(boot, magic);
    return v;
}

void keepSettled(KeptBoot& boot, uint32_t magic) {
    boot.unplannedRestores = 0;
    sealBoot(boot, magic);
}

const char* keepVerdictText(KeepVerdict v) {
    switch (v) {
        case KeepVerdict::restore: return "restored";
        case KeepVerdict::fresh: return "nothing kept";
        case KeepVerdict::switchedOff: return "keeping is switched off (keep on)";
        case KeepVerdict::powerCut: return "power cut: nothing kept";
        case KeepVerdict::failSafe: return "two crashes right after restoring: starting fresh (fail-safe)";
        case KeepVerdict::implausible: return "the last boot's length is implausible: starting fresh";
    }
    return "";
}

int64_t restoredEpoch(const KeptClock& k, uint32_t magic, double sinceBootS) {
    if (!valid(k, magic) || k.epoch < 1'700'000'000) return 0;
    return k.epoch + 1 + int64_t(sinceBootS);
}

}  // namespace hub
