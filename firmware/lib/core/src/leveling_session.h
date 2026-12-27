#pragma once
#include <string>

#include "core_time.h"
#include "leveling.h"

/// Leveling, as the phone shows it in CarPlay (docs/MESSAGES.md, "Leveling"): when it's on, and its messages. One at a time,
/// whoever asked. Plain C++, tested natively; ble_link sends.
namespace hub {

/// It ends by itself, so a phone that has gone doesn't keep it on.
constexpr Millis kLevelingAtMost = 30 * kMinute;

class LevelingSession {
public:
    /// A new one, in place of any that's on. The app makes the id.
    void start(const std::string& id, Millis now);
    /// Picking up after a lost connection. False: that one is over, and this never starts one.
    bool resume(const std::string& id) const { return on_ && id == id_; }
    /// `id` empty: whichever is on. False: that one wasn't on.
    bool stop(const std::string& id);
    /// Call often. True: it has just ended by itself.
    bool update(Millis now);
    /// A reading went out. Returns how long after the one before, for the log.
    Millis sent(Millis now);

    bool on() const { return on_; }
    const std::string& id() const { return id_; }
    /// Why the session with this id is over: "stopped", "time", or "unknown" (before a restart).
    const char* why(const std::string& id) const { return id == id_ && !on_ ? why_ : "unknown"; }
    /// For the log: "after 6 min, 358 readings, at most 1.2 s apart".
    std::string summary(Millis now) const;

private:
    std::string id_;
    const char* why_ = "unknown";
    bool on_ = false;
    Millis startedAt_ = 0, lastSent_ = 0, longestGap_ = 0;
    int readings_ = 0;
};

/// What the Level page shows, as the message says it. `freshS`: how long it counts as current.
std::string levelingMessage(const std::string& id, const LevelPage& p, int freshS);
std::string levelingOver(const std::string& id, const char* why);

}  // namespace hub
