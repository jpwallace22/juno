#pragma once
#include <optional>
#include <string>
#include <utility>

#include "core_time.h"
#include "leveling.h"

/// Leveling, as the phone shows it in CarPlay (docs/MESSAGES.md, "Leveling"): when it's on, and its messages. One at a time,
/// whoever asked. Plain C++, tested natively; ble_link sends.
namespace hub {

/// It ends by itself: once the van has stayed level, and in any case, so a phone that has gone doesn't keep it on.
constexpr Millis kLevelFor = 2 * kMinute, kLevelingAtMost = 30 * kMinute;

class LevelingSession {
public:
    /// A new one, in place of any that's on. The app makes the id.
    void start(const std::string& id, Millis now);
    /// Picking up after a lost connection. False: that one is over, and this never starts one.
    bool resume(const std::string& id) const { return on_ && id == id_; }
    /// `id` empty: whichever is on. False: that one wasn't on.
    bool stop(const std::string& id);
    /// Call often, with `level` when there's a new reading: whether the van is level both ways. An old one says nothing, so a
    /// dead sensor can't end it as level. True: it has just ended by itself.
    bool update(Millis now, std::optional<bool> level = {});
    /// A reading went out. Returns how long after the one before, for the log.
    Millis sent(Millis now);

    bool on() const { return on_; }
    const std::string& id() const { return id_; }
    /// Why the session with this id is over: "level", "time", "stopped", or "unknown" (before a restart).
    const char* why(const std::string& id) const { return id == id_ && !on_ ? why_ : "unknown"; }
    /// For the log: "after 6 min, 358 readings, at most 1.2 s apart".
    std::string summary(Millis now) const;

private:
    std::string id_;
    const char* why_ = "unknown";
    bool on_ = false;
    Millis startedAt_ = 0, lastSent_ = 0, longestGap_ = 0;
    std::optional<Millis> levelSince_;
    int readings_ = 0;
};

/// The hub's own screen while leveling: it opens the Level page, and takes it away again at the end if nobody has moved on.
class LevelingScreen {
public:
    /// Leveling started. `there`: someone already has the page open, so it's theirs to close.
    void started(bool there) { ours_ = !there; }
    /// Someone changed the page, or the screen went dark.
    void moved() { ours_ = false; }
    /// Leveling is over. True: go back to the dashboard.
    bool over() { return std::exchange(ours_, false); }

private:
    bool ours_ = false;
};

/// What the Level page shows, as the message says it. `freshS`: how long it counts as current.
std::string levelingMessage(const std::string& id, const LevelPage& p, int freshS);
std::string levelingOver(const std::string& id, const char* why);

}  // namespace hub
