#pragma once
#include <cstdint>
#include <optional>

/// The fan's buttons, one press at a time (docs/FAN-PLAN.md §4). Decides which pins are held and until
/// when; the caller sets the pins and calls back on a timer of its own, so a press ends on time whatever
/// else the board is doing. No hardware here; tested in test/test_press.
namespace board {

enum class Button : uint8_t { none, power, faster, slower, direction, automatic, hold, lid };

/// The pins to hold, one bit each.
enum Pin : uint8_t { kPower = 1, kFaster = 2, kSlower = 4, kDirection = 8, kAuto = 16 };

/// All in ms, set by the hub.
struct Timing {
    uint16_t tap = 150;    // VanTurtle: at least 150, the fan looks about every 50
    uint16_t power = 750;  // VanTurtle: On/Off needs about this on some fans
    uint16_t hold = 3500;  // Auto held: past 3 s puts the thermostat back to 78°F
    uint16_t gap = 300;    // released between presses, or two would count as one
};
constexpr uint16_t kLongestPress = 5000;  // a held button blocks the fan's own keypad

enum class Answer : uint8_t {
    pressing,  // started, or will once the gap is over
    already,   // this number is under way or done: not pressed again
    busy,      // another press is under way
    refused,   // an older number, or no such button
};

class Presser {
public:
    Answer press(uint32_t number, Button b, uint32_t now);
    /// The pins to hold from now on. Call when `due` says, and after press().
    uint8_t tick(uint32_t now);
    /// How long until tick() has something to do; nothing when idle.
    std::optional<uint32_t> due(uint32_t now) const;
    uint32_t lastDone() const { return done_; }  // the last press finished and released; 0 since the start
    bool busy() const { return state_ == State::waiting || state_ == State::held; }
    void set(const Timing& t) { timing_ = t; }  // from the next press on

private:
    /// gap: released, and too soon for the next. waiting: the next is asked for, still in the gap.
    enum class State : uint8_t { idle, waiting, held, gap };
    State state_ = State::idle;
    uint32_t since_ = 0, for_ = 0;  // when this state began, and how long it lasts
    uint8_t pins_ = 0;              // of the press under way
    uint16_t length_ = 0;
    uint32_t number_ = 0, done_ = 0;
    Timing timing_;

    void enter(State s, uint32_t now, uint32_t lasts) { state_ = s, since_ = now, for_ = lasts; }
};

}  // namespace board
