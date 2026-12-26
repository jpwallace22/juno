#include "wifi_machine.h"

namespace hub {

WifiMachine::Action WifiMachine::tick(Millis now, bool linkUp) {
    switch (state_) {
        case State::off:
            if (!checked_ || now - lastCheck_ >= cfg_.checkEvery) {
                checked_ = true;
                lastCheck_ = now;
                return Action::scan;
            }
            return Action::none;
        case State::joining:
            if (linkUp) {
                state_ = State::connected;
                answered_ = true;
                losing_ = false;
                return Action::connected;
            }
            if (now - joinStart_ >= cfg_.joinTimeout) {
                state_ = State::off;
                answered_ = true;
                lastCheck_ = now;
                return Action::radioOff;
            }
            return Action::none;
        case State::connected:
            if (linkUp) {
                losing_ = false;
                return Action::none;
            }
            if (!losing_) {
                losing_ = true;
                lostSince_ = now;
                return Action::none;
            }
            if (now - lostSince_ >= cfg_.lostAfter) {
                state_ = State::off;
                lastCheck_ = now;
                return Action::lost;
            }
            return Action::none;
    }
    return Action::none;
}

WifiMachine::Action WifiMachine::scanned(bool found, Millis now) {
    if (state_ != State::off) return Action::none;
    if (!found) {
        answered_ = true;
        return Action::radioOff;
    }
    state_ = State::joining;
    joinStart_ = now;
    return Action::join;
}

}  // namespace hub
