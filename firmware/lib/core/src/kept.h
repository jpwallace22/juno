#pragma once
#include <cstddef>
#include <cstdint>

#include "ring.h"

/// What the hub keeps through a restart (not a power cut): its rings of history and log lines sit in
/// memory that startup leaves alone, each with a small header saying where the ring stands; the clock
/// sits beside the chip's own restart-proof memory. On the next boot the hub checks the header and the
/// data, shifts the old times back by how long the last boot ran, and carries on; anything that
/// doesn't add up is dropped, which is where it would have started anyway. Plain logic, tested natively.
namespace hub {

/// Bumped whenever what's kept changes shape (Sample, the log line, the capacities): a firmware update
/// that changes it starts fresh rather than misreading the old layout.
constexpr uint32_t kKeptLayout = 3;  // 3: the charger's state, and Space Beam's and the fan's watts, in Sample

/// A ring's position, kept beside its storage. `check` covers the other fields.
struct KeptRing {
    uint32_t magic = 0;
    uint32_t layout = 0;
    uint32_t capacity = 0;
    uint32_t head = 0, filled = 0;
    uint32_t sentUpTo = 0;  // log lines: the newest id the server has (that boot's numbering)
    uint32_t check = 0;
};

/// The clock, written every second while the hub knows the time: the time then and the uptime then.
struct KeptClock {
    uint32_t magic = 0;
    uint32_t layout = 0;
    int64_t epoch = 0;     // Unix seconds
    uint32_t uptimeS = 0;  // that boot's uptime at `epoch`
    uint32_t check = 0;
};

/// The restart-loop fail-safe: unplanned restarts that restored kept data, in a row. If kept data ever
/// crashed the hub as it started, it would crash on every start; after kMaxRestoreCrashes such restarts
/// the hub stops restoring until it has run kSettleS without one (keepSettled).
struct KeptBoot {
    uint32_t magic = 0;
    uint32_t layout = 0;
    uint32_t unplannedRestores = 0;
    uint32_t check = 0;
};
constexpr uint32_t kMaxRestoreCrashes = 2;
constexpr uint32_t kSettleS = 5 * 60;
/// The last boot's length is believable up to this (60 days); beyond it, kept data is dropped.
constexpr int64_t kMaxBootS = 60LL * 24 * 3600;

enum class KeepVerdict { restore, fresh, switchedOff, powerCut, failSafe, implausible };
/// At boot: restore the kept history, log and clock, or start fresh, and why. `lastBootS`: the last boot's
/// length from the kept clock (-1 if none). Updates the fail-safe count (reseals `boot`).
KeepVerdict keepAtBoot(KeptBoot& boot, uint32_t magic, bool switchedOn, bool powerCut, bool unplanned,
                       int64_t lastBootS);
void keepSettled(KeptBoot& boot, uint32_t magic);  // the hub ran kSettleS: the count starts again
const char* keepVerdictText(KeepVerdict v);

uint32_t keptCheck(const KeptRing& k);
uint32_t keptCheck(const KeptClock& k);
void seal(KeptRing& k, uint32_t magic);  // sets magic, layout and check
void seal(KeptClock& k, uint32_t magic);
bool valid(const KeptRing& k, uint32_t magic, size_t capacity);
bool valid(const KeptClock& k, uint32_t magic);

/// The clock after a restart: the kept time plus the time since (the kept second is at most a second
/// old, and `sinceBootS` covers the boot). 0 if the kept clock isn't valid or never knew the time.
int64_t restoredEpoch(const KeptClock& k, uint32_t magic, double sinceBootS);

/// Takes over a kept ring: `adopt` its position (KeptRing), then check the entries run in order by
/// `key` (oldest to newest, strictly rising); if they don't, the ring is cleared. Returns how many kept.
template <typename T, typename Key>
size_t adoptKept(Ring<T>& ring, T* storage, const KeptRing& k, Key key) {
    ring.adopt(storage, k.capacity, k.head, k.filled);
    T prev{}, cur{};
    for (size_t back = ring.count(); back-- > 0;) {
        ring.at(back, cur);
        if (back + 1 < ring.count() && !(key(prev) < key(cur))) {
            ring.clear();
            return 0;
        }
        prev = cur;
    }
    return ring.count();
}

}  // namespace hub
