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
bool isStep(Button b) { return b == Button::faster || b == Button::slower; }
}  // namespace

uint32_t Presser::length(Button b) const {
    const uint16_t ms = b == Button::power  ? timing_.power
                        : b == Button::hold ? timing_.hold
                        : isStep(b)         ? timing_.step
                                            : timing_.tap;
    return std::min(ms, kLongestPress);
}

uint32_t Presser::pause(Button after, Button before) const {
    return std::min(isStep(after) && isStep(before) ? timing_.stepGap : timing_.gap, kLongestPress);
}

Answer Presser::press(uint32_t number, Button b, uint32_t now) {
    if (!pinsFor(b) || !number) return Answer::refused;
    if (number == done_ || (busy() && (number == now_.number || number == next_.number))) return Answer::already;
    if (number < done_) return Answer::refused;
    if (busy()) {
        if (next_.number || number < now_.number || !isStep(b) || !isStep(now_.button)) return Answer::busy;
        next_ = {number, b};
        return Answer::pressing;
    }
    const uint32_t rest = pause(now_.button, b);
    const bool resting = state_ == State::gap && now - since_ < rest;
    now_ = {number, b};
    if (resting) state_ = State::waiting, for_ = rest;  // the rest of the gap first
    else enter(State::held, now, length(b));
    return Answer::pressing;
}

uint8_t Presser::tick(uint32_t now) {
    if (state_ != State::idle && now - since_ >= for_) {
        switch (state_) {
            case State::waiting: enter(State::held, now, length(now_.button)); break;
            case State::held:
                done_ = now_.number;
                if (next_.number) {
                    enter(State::waiting, now, pause(now_.button, next_.button));
                    now_ = next_, next_ = {};
                } else {
                    enter(State::gap, now, std::min(std::max(timing_.gap, timing_.stepGap), kLongestPress));
                }
                break;
            default: state_ = State::idle; break;
        }
    }
    return state_ == State::held ? pinsFor(now_.button) : 0;
}

std::optional<uint32_t> Presser::due(uint32_t now) const {
    if (state_ == State::idle) return std::nullopt;
    const uint32_t gone = now - since_;
    return gone >= for_ ? 0 : for_ - gone;
}

}  // namespace board
