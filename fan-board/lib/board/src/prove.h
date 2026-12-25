#pragma once
#include <cstdint>

/// Whether a firmware update is good. The one thing it must never lose is the way to be updated again: it
/// counts as good once it has been on the van Wi-Fi, ready for the next update, for kSteadyMs in a row, and
/// has been asked for an update over Bluetooth (the only way to get its Wi-Fi on later: window.h). If it can't manage that within kProveWithinMs it goes back to the previous one.
namespace board {

enum class Verdict { wait, good, rollBack };

constexpr uint32_t kSteadyMs = 20 * 1000;
constexpr uint32_t kProveWithinMs = 10 * 60 * 1000;

class Prove {
public:
    explicit Prove(bool pending) : pending_(pending) {}  // pending: a new firmware's first run
    bool pending() const { return pending_; }
    /// Call often. `asked`: an update was asked for just now. Gives `good` or `rollBack` once, then `wait`.
    Verdict update(uint32_t now, bool updatable, bool asked) {
        if (!pending_) return Verdict::wait;
        asked_ |= asked;
        if (!updatable) steady_ = false;
        else if (!steady_) steady_ = true, since_ = now;
        const Verdict v = asked_ && steady_ && now - since_ >= kSteadyMs ? Verdict::good
                          : now >= kProveWithinMs                        ? Verdict::rollBack
                                                                         : Verdict::wait;
        if (v != Verdict::wait) pending_ = false;
        return v;
    }

private:
    bool pending_;
    bool steady_ = false, asked_ = false;
    uint32_t since_ = 0;
};

}  // namespace board
