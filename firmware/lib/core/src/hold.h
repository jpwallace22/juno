#pragma once
#include "core_time.h"

/// Holding down a - or + button: one step at once, as a tap; then, held, steps that repeat until it's let go.
/// The same rule as the phone's and watch's (JunoKit Hold). No drawing here (ui.h stepButton); tested in
/// test/test_hold.
namespace hub {

class Hold {
public:
    /// Held for two seconds, the timer's steps get bigger and the degrees' quicker.
    enum class Kind : uint8_t { timer, degrees };
    struct Step {
        bool now = false;  // take one
        bool big = false;  // a big one (the timer: 15 minutes)
    };

    void press(Kind k, Millis now) { kind_ = k, from_ = now, next_ = now + kWait, down_ = true, repeated_ = false; }
    /// Call often while it's down. Never more than one step a call: a slow screen doesn't make it jump.
    Step held(Millis now);
    /// Let go (or slid off, or it stopped meaning anything). True if that was a tap: the step is still to be taken.
    bool release();
    bool down() const { return down_; }

private:
    static constexpr Millis kWait = 400, kLong = 2 * kSecond;
    Kind kind_ = Kind::degrees;
    Millis from_ = 0, next_ = 0;
    bool down_ = false, repeated_ = false;
};

}  // namespace hub
