#pragma once
#include <cstdint>

/// When the board's Wi-Fi is on: only for updates. It stays off until the hub asks, then runs for
/// kWindowMs, and all through a new firmware's trial (prove.h). Bluetooth has the radio to itself otherwise.
namespace board {

constexpr uint32_t kWindowMs = 10 * 60 * 1000;

class Window {
public:
    void ask(uint32_t now) { open_ = true, since_ = now; }
    /// Call often.
    bool on(uint32_t now, bool trial) {
        if (open_ && now - since_ >= kWindowMs) open_ = false;
        return open_ || trial;
    }

private:
    bool open_ = false;
    uint32_t since_ = 0;
};

}  // namespace board
