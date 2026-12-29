#pragma once
#include <cstdint>
#include <vector>

/// Whose turn it is with the one Bluetooth radio, which makes one connection at a time: a press goes before a reading,
/// and among equals whoever asked first. Not thread-safe: radio.cpp holds the lock.
namespace hub {

/// What the radio is wanted for, the most urgent first.
enum class RadioFor : uint8_t { press, reading, test };

class RadioTurns {
public:
    using Ticket = uint32_t;

    /// Joins the line.
    Ticket ask(RadioFor what) {
        waiting_.push_back({++last_, what});
        return last_;
    }
    /// Takes the turn, if the radio is free and nobody goes before this one.
    bool take(Ticket t) {
        if (busy_ || waiting_.empty()) return false;
        auto next = waiting_.begin();
        for (auto it = waiting_.begin(); it != waiting_.end(); ++it)
            if (it->what < next->what) next = it;
        if (next->ticket != t) return false;
        waiting_.erase(next);
        return busy_ = true;
    }
    void done() { busy_ = false; }

private:
    struct Waiting {
        Ticket ticket;
        RadioFor what;
    };
    std::vector<Waiting> waiting_;  // in the order they asked
    Ticket last_ = 0;
    bool busy_ = false;
};

}  // namespace hub
