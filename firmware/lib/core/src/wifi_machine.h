#pragma once
#include "core_time.h"

/// When to look for, join and drop the van Wi-Fi (docs/HUB.md, "Space Beam and the server"). Pure logic: the hub carries
/// out the returned actions with the real radio; tests drive it with a simulated clock.
namespace hub {

class WifiMachine {
public:
    enum class State { off, joining, connected };
    enum class Action { none, scan, join, radioOff, connected, lost };

    struct Config {
        Millis checkEvery = kMinute;
        Millis joinTimeout = 20 * kSecond;
        Millis lostAfter = 10 * kSecond;
    };

    WifiMachine() = default;
    explicit WifiMachine(const Config& c) : cfg_(c) {}

    /// Call often. `linkUp` = the radio reports an association.
    Action tick(Millis now, bool linkUp);
    /// After Action::scan, whenever the search ends: whether the van network was seen. Returns join or radioOff.
    Action scanned(bool found, Millis now);

    State state() const { return state_; }
    /// Whether the network is there or not is known: false after a start, until the first search or join has ended.
    bool answered() const { return answered_; }

private:
    Config cfg_;
    State state_ = State::off;
    bool checked_ = false;  // first check happens right away
    Millis lastCheck_ = 0, joinStart_ = 0, lostSince_ = 0;
    bool losing_ = false;
    bool answered_ = false;
};

}  // namespace hub
