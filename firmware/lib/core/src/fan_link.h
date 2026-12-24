#pragma once
#include "core_time.h"

/// When the hub connects to the fan's board, and when it lets go (docs/internal/FAN-PLAN.md §4). Its measurements are
/// broadcast, so the connection is only for pressing. It's always kept, so a tap takes effect at once: connecting
/// takes 2 s, and up to 4. No Bluetooth here; tested in test/test_fan_link.
namespace hub::fan {

class LinkKeeper {
public:
    enum class Do { nothing, open, close, giveUp };
    /// `open`: connected now. `needed`: there's something to press. `watching`: someone's looking at a screen, so
    /// after a failure it tries again sooner.
    /// `heard`: its broadcasts are reaching the hub.
    Do next(Millis now, bool open, bool needed, bool watching, bool heard = true);
    void failed(Millis now);  // an attempt to open didn't work
    /// Leaves the board to someone else for a while (its update, the Mac's tests); 0 takes it back.
    void release(Millis now, Millis lasts) { releasedUntil_ = now + lasts; }
    bool released(Millis now) const { return now < releasedUntil_; }

private:
    static constexpr int kTries = 3;
    static constexpr Millis kBetween = kSecond, kWatchingRetry = 15 * kSecond, kRetry = kMinute;
    int tries_ = 0;                    // failed, for the request at hand
    Millis failedAt_ = 0;              // 0: never
    Millis releasedUntil_ = 0;
    bool forRequest_ = false;          // the last attempt was for something to press
};

}  // namespace hub::fan
