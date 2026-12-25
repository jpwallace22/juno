#pragma once
#include "core_time.h"

/// Watching or idle (docs/HUB.md, "Watching and idle"): who holds the battery and heater, which accept one
/// connection at a time. Watching: someone is looking (a Juno client on Bluetooth, Juno's live view
/// through the server, or the hub's screen awake), so the hub holds both and reads them every 5 s.
/// Idle: it visits them every 5 min and leaves them free for the makers' apps in between. A watcher
/// leaving starts a 30 s grace period before idle, so a quick reconnect doesn't drop the links.
namespace hub {

enum class Mode { idle, watching };

constexpr Millis kWatchingReadEvery = 5 * kSecond;
constexpr Millis kIdleVisitEvery = 5 * kMinute;
constexpr Millis kWatchGrace = 30 * kSecond;

class ModeMachine {
public:
    /// Call often with whether anyone is watching right now. Returns the mode.
    Mode update(Millis now, bool watcher) {
        changed_ = false;
        watcherNow_ = watcher;
        if (watcher) {
            lastWatcher_ = now;
            if (mode_ != Mode::watching) mode_ = Mode::watching, changed_ = true;
        } else if (mode_ == Mode::watching && (skipGrace_ || now - lastWatcher_ >= kWatchGrace)) {
            mode_ = Mode::idle, changed_ = true;
        }
        skipGrace_ = false;  // applies to this update only
        return mode_;
    }

    /// Skips the grace for the next update only: without a watcher then, it goes idle at once
    /// (console "idle").
    void endGrace() { skipGrace_ = true; }

    Mode mode() const { return mode_; }
    bool changed() const { return changed_; }  // the last update switched modes
    /// In grace: still watching, but nobody was at the last update (for up to kWatchGrace).
    bool inGrace() const { return mode_ == Mode::watching && !watcherNow_; }
    /// How often the battery and heater are read in the current mode.
    Millis readEvery() const { return mode_ == Mode::watching ? kWatchingReadEvery : kIdleVisitEvery; }

private:
    Mode mode_ = Mode::idle;
    Millis lastWatcher_ = 0;
    bool changed_ = false;
    bool watcherNow_ = false;
    bool skipGrace_ = false;
};

}  // namespace hub
