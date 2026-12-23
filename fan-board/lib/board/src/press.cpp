#include "press.h"

#include <algorithm>

namespace board {

namespace {
uint8_t pinsFor(Button b) {
    switch (b) {
        case Button::power: return kPower;
        case Button::faster: return kFaster;
        case Button::slower: return kSlower;
        case Button::direction: return kDirection;
        case Button::automatic:
        case Button::hold: return kAuto;
        case Button::lid: return kFaster | kSlower;
        default: return 0;
    }
}
}  // namespace

Answer Presser::press(uint32_t number, Button b, uint32_t now) {
    const uint8_t pins = pinsFor(b);
    if (!pins || !number) return Answer::refused;
    if (number == done_ || (busy() && number == number_)) return Answer::already;
    if (number < done_) return Answer::refused;
    if (busy()) return Answer::busy;
    number_ = number, pins_ = pins;
    const uint16_t length = b == Button::power ? timing_.power : b == Button::hold ? timing_.hold : timing_.tap;
    length_ = std::min(length, kLongestPress);
    const bool resting = state_ == State::gap && now - since_ < for_;
    if (resting) state_ = State::waiting;  // the rest of the gap first
    else enter(State::held, now, length_);
    return Answer::pressing;
}

uint8_t Presser::tick(uint32_t now) {
    if (state_ != State::idle && now - since_ >= for_) {
        switch (state_) {
            case State::waiting: enter(State::held, now, length_); break;
            case State::held:
                done_ = number_;
                enter(State::gap, now, std::min(timing_.gap, kLongestPress));
                break;
            default: state_ = State::idle; break;
        }
    }
    return state_ == State::held ? pins_ : 0;
}

std::optional<uint32_t> Presser::due(uint32_t now) const {
    if (state_ == State::idle) return std::nullopt;
    const uint32_t gone = now - since_;
    return gone >= for_ ? 0 : for_ - gone;
}

}  // namespace board
