#pragma once
#include <functional>
#include <optional>

#include "fanlink.h"
#include "press.h"

/// One Bluetooth connection to the board: only someone with the secret gets to press anything, and someone
/// without it can't sit on the board's only connection. No Bluetooth here; tested in test/test_session.
namespace board {

constexpr uint32_t kSignInWithinMs = 5000;

class Session {
public:
    using Press = std::function<Answer(uint32_t number, Button b)>;
    using Set = std::function<void(const Timing&)>;
    using Update = std::function<void()>;
    /// Without a secret (nothing set up) nobody gets in.
    Session(std::optional<std::array<uint8_t, 16>> secret, Press press, Set set, Update update)
        : secret_(secret), press_(std::move(press)), set_(std::move(set)), update_(std::move(update)) {}

    void connected(uint32_t now) { here_ = true, in_ = wrong_ = false, since_ = now; }
    void disconnected() { here_ = in_ = wrong_ = false; }
    bool signedIn() const { return in_; }
    fanlink::Tell received(const uint8_t* d, size_t n);
    /// Time to hang up: a wrong secret, or none in time.
    bool hangUp(uint32_t now) const { return here_ && !in_ && (wrong_ || now - since_ >= kSignInWithinMs); }

private:
    std::optional<std::array<uint8_t, 16>> secret_;
    Press press_;
    Set set_;
    Update update_;
    bool here_ = false, in_ = false, wrong_ = false;
    uint32_t since_ = 0;
};

}  // namespace board
