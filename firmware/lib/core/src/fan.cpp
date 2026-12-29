#include "fan.h"

#include <algorithm>
#include <cmath>

namespace hub::fan {

namespace {
constexpr Millis kUnreachable = 10 * kSecond;  // no report for this long
// How the real fan behaves: recorded 2026-12-23 (docs/HUB.md, "Roof fan").
constexpr Millis kLidMoves = 8 * kSecond;    // nothing that moves the lid while it's moving; its motor draws for 7 s
constexpr Millis kLidArrives = 4 * kSecond;  // sooner than that, a peak isn't the lid reaching its end
constexpr Millis kReverses = 6 * kSecond;    // it stops for 5 s in between
constexpr double kLidPeak =
    0.39;  // amps, just under one of the board's steps: the lid's motor at its end (0.7 to 1.5); moving, it draws 0.2
// Stopping it starts its lid closing; a press at once turns it round, open again in 2 s.
constexpr Millis kAtOnce = 1500;               // from one press to the other: later, it takes longer to come back
constexpr Millis kTurnedRound = 4500;          // by then (3.3 from speed 9), but still closing if that press was missed
constexpr Millis kStillDrawing = 9 * kSecond;  // longer than the lid ever takes: the fan never stopped
constexpr double kStartsAbove = 0.25;          // amps: the lid's motor alone draws less until its end
constexpr Millis kStarts = 10 * kSecond, kStops = 11 * kSecond, kLights = 3 * kSecond;  // longest a press takes to show
constexpr Millis kSettlesFaster = 3 * kSecond,
                 kSettlesSlower = 5 * kSecond;  // before its power means anything: it coasts
constexpr Millis kSettlesReversed = 11 * kSecond, kSettlesStarted = 4 * kSecond;
constexpr Millis kStoppedByHand = 7 * kSecond;  // longer than a reversal
constexpr Millis kChangedByHand = 9 * kSecond;  // longer than the lid's motor runs
constexpr Millis kStrongDraw = 2500;            // above kLidPeak for longer than the lid does: it's the fan
constexpr Millis kLightByHand = 2 * kSecond;
constexpr Millis kMissed = 2500;  // between reports: one was
constexpr Millis kTimerRetry = 30 * kSecond;
constexpr Millis kMeasureFrom = 3 * kSecond, kMeasureFor = 2 * kSecond;  // calibrating: each speed
constexpr int kReset = 78;

bool pressesLid(Button b) {
    return b == Button::power || b == Button::lid || b == Button::automatic || b == Button::hold;
}
}  // namespace

// ---- Speed from power

bool Calibration::running(double v, double a) const {
    if (!done()) return v * a > 1;  // it idles at a tenth of a watt; speed 1 takes a few
    return v > 0 && a * volts / v > amps[1] / 2;
}

std::optional<int> Calibration::speed(double v, double a) const {
    if (!done() || !running(v, a)) return std::nullopt;
    const double at = a * volts / v;
    int best = 1;
    for (int s = 2; s <= 10; s++)
        if (std::fabs(amps[s] - at) < std::fabs(amps[best] - at)) best = s;
    for (int s = 1; s <= 10; s++)
        if (s != best && std::fabs(amps[s] - amps[best]) < amps[best] * 0.06) return std::nullopt;
    return best;
}

int timerStep(int leftS, bool up, int by) {
    const int left = (leftS + 59) / 60;  // as shown
    return up ? std::min((left / by + 1) * by, kTimerMost) : std::max((left - 1) / by * by, 0);
}

// ---- Saved, shown

Controller::Controller(const Saved& s, int awayS)
    : auto_(s.autoOn), running_(s.running), lidOpen_(s.lidOpen), airOut_(s.airOut), speed_(s.speed),
      fanTemp_(s.fanTemp), wantedTemp_(s.wantedTemp), lastSpeed_(s.lastSpeed), calibration_(s.calibration),
      sent_{s.lastNumber - (s.ahead != Button::none), s.inFlight}, ahead_{s.lastNumber, s.ahead}, number_(s.lastNumber),
      boot_(s.boot), timerOn_(s.timerLeftS > 0), timerLeft_(std::max(0, s.timerLeftS - awayS)) {}

Saved Controller::saved(Millis now) const {
    Saved s;
    s.autoOn = auto_, s.running = running_, s.lidOpen = lidOpen_, s.airOut = airOut_;
    s.speed = speed_, s.lastSpeed = lastSpeed_, s.wantedTemp = wantedTemp_, s.fanTemp = fanTemp_;
    if (timerOn_)
        s.timerLeftS = !timerSet_        ? std::max(1, timerLeft_)
                       : now < timerEnd_ ? int((timerEnd_ - now + 999) / kSecond)
                                         : 1;
    s.lastNumber = number_, s.inFlight = sent_.button, s.ahead = ahead_.button, s.boot = boot_;
    s.calibration = calibration_;
    return s;
}

View Controller::view(Millis now) const {
    View v;
    v.known = lastAt_ > 0;
    v.reachable = reachable(now);
    v.busy = busy_ || (v.reachable && (sent_.button != Button::none || check_ != Button::none));
    v.resyncing = resync_ > 0 || (busy_ && resync_ < 0);
    v.calibrating = cal_.on;
    const bool asked = busy_ && !timerOff_;  // a timer that ran out shows the fan as it is until it stops
    v.mode = asked ? target_.mode : mode();
    v.running = v.mode == Mode::manual || (v.mode == Mode::automatic && auto_ && running_);
    v.lidOpen =
        v.mode == Mode::vent ||
        (v.mode == Mode::automatic ? v.running : v.mode == Mode::manual && (asked ? target_.lidOpen : lidOpen_));
    v.airOut = asked ? target_.airOut : airOut_;
    v.speed = !v.running ? 0 : asked && v.mode == Mode::manual ? target_.speed : speed_;
    v.setTemp = asked || !auto_ ? wantedTemp_ : fanTemp_.value_or(wantedTemp_);
    if (timerOn_) v.timerLeftS = !timerSet_ ? timerLeft_ : now < timerEnd_ ? int((timerEnd_ - now + 999) / kSecond) : 0;
    v.watts = last_.volts * last_.amps;
    v.note = note_;
    return v;
}

bool Controller::reachable(Millis now) const { return lastAt_ > 0 && now - lastAt_ <= kUnreachable; }

/// The calibration was made with the lid open and air out; otherwise the draw means something else.
std::optional<int> Controller::measuredSpeed() const {
    if (!auto_ && !(lidOpen_ && airOut_)) return std::nullopt;
    return calibration_.speed(last_.volts, last_.amps);
}

/// Long enough since the last change, and no longer changing.
bool Controller::settled(Millis now) const {
    if (lastAt_ < settleAt_) return false;
    return std::fabs(last_.amps - ampsBefore_) <= 0.08 * std::fabs(last_.amps) || now >= settleAt_ + 5 * kSecond;
}

/// A draw from standing still that's lasted longer than the lid's motor does, or is stronger.
bool Controller::fanStarted(Millis now) const {
    return turning() && (now - drawSince_ >= kChangedByHand || (strongSince_ && now - strongSince_ >= kStrongDraw));
}

/// Follows the lid's motor: from the hub's own press, or by hand with the fan stopped.
void Controller::drew(const Report& r, Millis now) {
    const bool first = !lastAt_, missed = first || now - lastAt_ > kMissed || (boot_ && r.boot != boot_);
    const bool was = turning(), is = calibration_.running(r.volts, r.amps), peaked = r.peak.value_or(0) >= kLidPeak;
    if (missed || !r.peak) lidBlind_ = true;
    if (peaked && now - sentAt_ >= kLidArrives) lidSeen_ = true;
    if (r.amps < kLidPeak) strongSince_ = 0;
    else if (!strongSince_) strongSince_ = now;
    if (is && (!was || missed)) drawSince_ = now, drawSeen_ = !missed, drawPeaked_ = false;
    if (is) drawPeaked_ = drawPeaked_ || (peaked && now - drawSince_ >= kLidArrives - kSecond);
    // It ended: with the fan off all along, and not from a press here, the lid was moved by hand.
    if (was && !is && !missed && drawSeen_ && (drawPeaked_ || peaked) && now - drawSince_ < kChangedByHand && !auto_ &&
        !running_ && sent_.button == Button::none && check_ == Button::none && drawSince_ > lidBusy_ + kSecond)
        lidOpen_ = !lidOpen_;
}

void Controller::clock(Millis now) {
    if (timerOn_ && !timerSet_) timerEnd_ = now + timerLeft_ * kSecond;
    timerSet_ = true;
}

// ---- Requests

uint8_t partsOf(const Request& q) {
    return uint8_t((q.mode ? 1 : 0) | (q.speed ? 2 : 0) | (q.airOut ? 4 : 0) | (q.lidOpen ? 8 : 0) |
                   (q.setTemp ? 16 : 0) | (q.timerMin ? 32 : 0) | (q.resync ? 64 : 0));
}

/// Start from what it's doing now, then change what was asked.
void Controller::aim() {
    if (busy_) return;
    target_.mode = mode();
    target_.speed = running_ && !auto_ ? speed_ : lastSpeed_;
    target_.airOut = airOut_;
    target_.lidOpen = lidOpen_;
}

void Controller::enter(Mode m) {
    target_.mode = m;
    target_.airOut = true;
    target_.lidOpen = m != Mode::off;
    target_.speed = lastSpeed_;
    stopTimer();
}

Answer Controller::request(const Request& q, Millis now) {
    clock(now);
    if (!reachable(now)) return note_ = "fan not responding", Answer::notResponding;
    const bool special = resync_ != 0 || cal_.on;
    const Mode at = shown();
    const Mode to = q.speed && at != Mode::automatic && !q.mode ? Mode::manual : q.mode.value_or(at);
    const bool changes = to != at;
    const bool lid = to == Mode::manual && (changes || (busy_ ? target_.lidOpen : lidOpen_));
    const bool moves = lid || (to == Mode::automatic && (changes || running_));

    const bool useSpeed = q.speed && to == Mode::manual, useTemp = q.setTemp && to == Mode::automatic;
    const bool useAir = q.airOut && moves, useLid = q.lidOpen && to == Mode::manual;
    const bool useTimer = q.timerMin && to == Mode::manual;
    const bool cancels = special && q.mode;  // any tap ends a resync, the mode it's in included
    if (!changes && !useSpeed && !useTemp && !useAir && !useLid && !useTimer && !q.resync && !cancels)
        return Answer::nothing;

    note_.clear();
    if (changes || useSpeed || useTemp || useAir || useLid || q.resync || cancels) {
        aim();
        if (timerOff_) stopTimer();
        resync_ = 0, cal_.on = false;
        if (changes) enter(to);
        if (useSpeed) target_.speed = lastSpeed_ = std::clamp(*q.speed, 1, 10);
        if (useTemp) wantedTemp_ = std::clamp(*q.setTemp, kColdest, kWarmest);
        if (useAir) target_.airOut = *q.airOut;
        if (useLid) target_.lidOpen = *q.lidOpen;
        if (q.resync) resync_ = 2;
        busy_ = true, tries_ = corrections_ = 0;
    }
    if (useTimer) {
        timerOff_ = false;
        timerOn_ = *q.timerMin > 0;
        timerEnd_ = now + *q.timerMin * kMinute;
    }
    return Answer::accepted;
}

Answer Controller::calibrate(Millis now) {
    clock(now);
    if (!reachable(now)) return note_ = "fan not responding", Answer::notResponding;
    aim();
    resync_ = 0;
    cal_ = {};
    cal_.on = true, cal_.slower = 10;
    busy_ = true, tries_ = corrections_ = 0;
    note_.clear();
    return Answer::accepted;
}

// ---- What the board says

void Controller::report(const Report& r, Millis now) {
    clock(now);
    const bool restarted = boot_ != 0 && r.boot != boot_;
    if (!lastAt_) stillSince_ = now;
    drew(r, now);
    ampsBefore_ = last_.amps, last_ = r, lastAt_ = now, boot_ = r.boot;
    number_ = std::max(number_, r.lastPress);
    if (restarted && r.powerCut) return powerLost();
    if (restarted) takesAhead_ = true;
    if (sent_.button == Button::none) return;
    while (sent_.button != Button::none && r.lastPress >= sent_.number) {
        const Button done = sent_.button;
        sent_ = ahead_, taken_ = aheadTaken_, ahead_ = {};
        finished(done, now);
        sentAt_ = sent_.button != Button::none ? now : sentAt_;
    }
    if (sent_.button == Button::none) return;
    const Button b = sent_.button;
    if (restarted) {
        // It may have happened. A hold can be done again safely; the rest count as pressed, never twice.
        // One sent in advance hadn't begun: the board reports as the first is done.
        sent_.button = Button::none, ahead_ = {};
        if (b == Button::hold) fanTemp_.reset();
        else finished(b, now);
    } else if (now - sentAt_ > kUnreachable && sentAt_ > 0) {
        sent_.button = Button::none, ahead_ = {};  // it never got there
    }
}

void Controller::taken(uint32_t number) {
    if (number == sent_.number) taken_ = true;
    else if (number == ahead_.number) aheadTaken_ = true;
}

void Controller::notSent(uint32_t number, Millis now, bool busy) {
    if (ahead_.button != Button::none && ahead_.number == number) {
        ahead_ = {};
        if (busy) takesAhead_ = false;
        return;
    }
    if (sent_.button == Button::none || sent_.number != number) return;
    sent_.button = Button::none;
    if (check_ != Button::none) check_ = Button::none;
    readyAt_ = std::max(readyAt_, now + 500);
}

/// The board pressed it. What can't be measured counts as done; the rest waits to be seen.
void Controller::finished(Button b, Millis now) {
    if (!sentAt_) sentAt_ = now;  // sent before a restart of the hub
    switch (b) {                  // the board itself keeps the pause between presses
        case Button::faster:
        case Button::slower: {
            const int d = b == Button::faster ? 1 : -1;
            if (auto_) {
                if (fanTemp_) fanTemp_ = std::clamp(*fanTemp_ + d, kColdest, kWarmest);
            } else {
                speed_ = std::clamp(speed_ + d, 1, 10), speedPressed_ = true;
                settleAt_ = std::max(settleAt_, now + (d > 0 ? kSettlesFaster : kSettlesSlower));
            }
            break;
        }
        case Button::direction:
            airOut_ = !airOut_;
            readyAt_ = std::max(readyAt_, now + kReverses);
            settleAt_ = std::max(settleAt_, now + kSettlesReversed);
            break;
        case Button::lid:
            lidOpen_ = !lidOpen_;
            if (!running_ && (!lidBlind_ || stop_.unproven)) check_ = b, checkBy_ = sentAt_ + kLidMoves + 2 * kSecond;
            break;
        case Button::hold:
            fanTemp_ = kReset;
            if (auto_) {
                if (resync_ == 2) resync_ = 1;
                break;
            }
            [[fallthrough]];
        case Button::automatic: check_ = b, checkBy_ = now + kLights; break;
        case Button::power:
            check_ = b, checkStart_ = !auto_ && !running_;
            checkBy_ = now + (checkStart_ ? kStarts : kStops);
            break;
        case Button::none: break;
    }
}

/// A measured press was seen to work.
void Controller::worked(Button b, Millis now) {
    if (b == Button::lid) return void(tries_ = 0);
    if (b != Button::power || checkStart_ || !stop_.unproven) tries_ = 0;
    if (b == Button::power) {
        if (checkStart_) {
            running_ = lidOpen_ = true;
            if (!speed_) speed_ = lastSpeed_;  // it starts as it last ran, not as it was asked
            speedPressed_ = true;
            settleAt_ = std::max(settleAt_, now + kSettlesStarted);
            stillSince_ = now;
        } else {
            auto_ = running_ = lidOpen_ = false;
            if (resync_ == 1) resync_ = -1;  // reset; now back to how it was
        }
    } else {
        const bool was = running_;
        auto_ = true, airOut_ = true;
        running_ = was && turning();
        stillSince_ = now;  // the lid stays as it was until the thermostat decides
        if (resync_ == 2 && b == Button::hold) resync_ = 1;
    }
}

/// The fan and board lost power together: it's stopped, the lid is where it was last sent, 78°F.
void Controller::powerLost() {
    const Button b = sent_.button != Button::none ? sent_.button : check_;
    const bool starting = check_ != Button::none ? checkStart_ : !auto_ && !running_;
    if (b == Button::power) lidOpen_ = starting;
    if (sent_.button == Button::lid) lidOpen_ = !lidOpen_;
    if (sent_.button == Button::direction) airOut_ = !airOut_;
    sent_.button = check_ = Button::none, ahead_ = {};
    stop_ = {};
    auto_ = running_ = false;
    fanTemp_ = kReset;
    busy_ = false, resync_ = 0, cal_.on = false, odd_ = 0;
    stopTimer();
}

/// Changes nobody asked for: the keypad, or presses from before a lost connection.
void Controller::watch(Millis now) {
    const bool light = last_.autoLight, turns = turning();
    if (auto_ && light) {                              // Auto runs and stops by itself; the lid goes with it
        if (turns && !running_ && !fanStarted(now)) {  // the lid's motor, maybe
            stillSince_ = now;
        } else if (turns) {
            if (!running_) lidBusy_ = std::max(lidBusy_, now + kLidMoves);
            running_ = lidOpen_ = true, stillSince_ = now;
            if (const auto s = measuredSpeed()) speed_ = *s;
        } else if ((running_ || lidOpen_) && now - stillSince_ >= kStoppedByHand) {  // cool: it's waiting
            running_ = lidOpen_ = false, lidBusy_ = std::max(lidBusy_, now + kLidMoves);
        }
        odd_ = 0;
        return;
    }
    const int odd = light != auto_                                        ? (light ? 1 : 2)
                    : turns && !running_ && lastAt_ >= lidBusy_ + kSecond ? 3
                    : !turns && running_ && lastAt_ >= settleAt_          ? 4
                                                                          : 0;
    if (odd != odd_) odd_ = odd, oddSince_ = now;
    if (odd) {
        if (odd == 3 ? !fanStarted(now) : now - oddSince_ < (odd == 4 ? kStoppedByHand : kLightByHand)) return;
        lidBusy_ = std::max(lidBusy_, now + kLidMoves);
        if (odd == 1) {
            auto_ = airOut_ = true, running_ = running_ && turns, stillSince_ = now;
        } else if (odd == 3) {
            running_ = lidOpen_ = true, speed_ = calibration_.speed(last_.volts, last_.amps).value_or(lastSpeed_);
        } else {
            auto_ = running_ = lidOpen_ = false;
            if (turns)
                running_ = lidOpen_ = true, speed_ = calibration_.speed(last_.volts, last_.amps).value_or(lastSpeed_);
        }
        odd_ = 0;
        if (!busy_ && mode() != Mode::manual) stopTimer();
        return;
    }
    // Its speed changed by hand.
    const auto s = running_ && !busy_ && settled(now) ? measuredSpeed() : std::nullopt;
    if (!s || *s == speed_) return void(oddSpeed_ = 0);
    if (*s != oddSpeed_) oddSpeed_ = *s, oddSpeedSince_ = now;
    else if (now - oddSpeedSince_ >= kChangedByHand) speed_ = lastSpeed_ = *s, oddSpeed_ = 0;
}

void Controller::giveUp(const char* why, Millis now) {
    busy_ = false, resync_ = 0, cal_.on = false;
    tries_ = corrections_ = 0;
    note_ = why;
    if (timerOff_) retryAt_ = now + kTimerRetry;
}

/// Stopping, with the lid wanted open: it's turned round at once instead of being left to close. Leaving Auto
/// shows by its light; from Manual the stop is taken as done, and proved after the lid's press.
bool Controller::turnsRound(Millis now) {
    if (check_ != Button::power || checkStart_ || !busy_ || resync_ || cal_.on || last_.autoLight) return false;
    const bool start = target_.mode == Mode::manual;
    if (target_.mode != Mode::vent && !start) return false;
    check_ = Button::none;
    stop_ = {!auto_, lidOpen_, sentAt_};
    worked(Button::power, now);
    lidBusy_ = now;
    return true;
}

/// The lid's press right after a stop. Its motor is done early if it turned round, late if that press was missed;
/// still drawing after that, the fan never stopped.
Controller::Seen Controller::lidAfterStop() {
    const Millis since = lastAt_ - sentAt_;
    const bool atOnce = sentAt_ - stop_.at < kAtOnce;
    if (stop_.wasOpen && since < kTurnedRound) return Seen::notYet;
    if (turning()) {
        if (since < kStillDrawing) return stop_.closing = stop_.wasOpen && atOnce, Seen::notYet;
        if (!stop_.unproven) return Seen::yes;
        running_ = true;  // Manual still, and the lid's press moved its lid
        lidOpen_ = !stop_.wasOpen;
        return Seen::no;
    }
    if (stop_.wasOpen) return stop_.closing ? (lidOpen_ = false, Seen::no) : Seen::yes;
    if (lidSeen_ || lidBlind_) return Seen::yes;
    return lastAt_ < checkBy_ ? Seen::notYet : (lidOpen_ = false, Seen::no);
}

/// Whether the press being checked is settled: seen to work, or not in time.
bool Controller::checked(Millis now) {
    if (check_ == Button::none) return true;
    if (turnsRound(now)) return true;
    if (lastAt_ <= sentAt_) return false;
    if (check_ == Button::lid && stop_.at) {
        const Seen seen = lidAfterStop();
        if (seen == Seen::notYet) return false;
        check_ = Button::none, stop_ = {};
        if (seen == Seen::yes) worked(Button::lid, now);
        else if (++tries_ >= 2) giveUp("no change", now);
        return true;
    }
    if (check_ == Button::power && checkStart_ && stop_.at && stop_.wasOpen) {  // over the lid's motor, still closing
        const Millis since = lastAt_ - sentAt_;
        if (since < 1500 || (last_.amps < kStartsAbove && since < kStillDrawing - kSecond / 2)) return false;
    }
    const bool ok = check_ == Button::lid     ? lidSeen_ || lidBlind_
                    : check_ != Button::power ? last_.autoLight
                    : checkStart_             ? turning() && !last_.autoLight
                                              : !turning() && !last_.autoLight;
    const Button b = check_;
    if (ok || lastAt_ >= checkBy_) stop_ = {};
    if (ok) {
        check_ = Button::none;
        worked(b, now);
    } else if (lastAt_ >= checkBy_) {  // judged on a report, not on silence
        check_ = Button::none;
        if (b == Button::hold) fanTemp_.reset();
        if (b == Button::lid) lidOpen_ = !lidOpen_;  // its motor never ran
        if (++tries_ >= 2) giveUp("no change", now);
    }
    return check_ == Button::none;
}

// ---- The next button

Button Controller::plan(Millis now) {
    const bool lidStill = now >= lidBusy_;
    auto whenStill = [&](Button b) { return lidStill ? b : Button::none; };
    const Button wait = Button::none;

    if (resync_ == 2) return whenStill(Button::hold);
    if (resync_ == 1) return whenStill(Button::power);
    if (cal_.on) return planCalibration(now);

    switch (target_.mode) {
        case Mode::off:
        case Mode::vent:
            if (auto_ || running_) return whenStill(Button::power);
            if (lidOpen_ != (target_.mode == Mode::vent)) return whenStill(Button::lid);
            break;
        case Mode::automatic:
            if (!auto_) return whenStill(fanTemp_ ? Button::automatic : Button::hold);
            if (!fanTemp_) return whenStill(Button::hold);
            if (*fanTemp_ != wantedTemp_) return *fanTemp_ < wantedTemp_ ? Button::faster : Button::slower;
            if (airOut_ != target_.airOut) return Button::direction;
            break;
        case Mode::manual:
            if (auto_ || !running_) return whenStill(Button::power);
            if (airOut_ != target_.airOut) return Button::direction;
            if (speed_ != target_.speed) return speed_ < target_.speed ? Button::faster : Button::slower;
            if (speedPressed_) {  // there by counting; does its power agree?
                if (!settled(now)) return wait;
                speedPressed_ = false;
                const auto s = measuredSpeed();
                if (s && *s != speed_) {
                    speed_ = *s;
                    if (++corrections_ > 2) giveUp("no change", now);
                    return wait;
                }
            }
            if (lidOpen_ != target_.lidOpen) return whenStill(Button::lid);
            break;
    }
    busy_ = false, resync_ = 0, corrections_ = 0;
    if (running_ && !auto_) lastSpeed_ = speed_;
    if (mode() != Mode::manual) stopTimer();
    return Button::none;
}

/// Manual, lid open, air out; down to speed 1; then each speed measured in turn, and back as it was.
Button Controller::planCalibration(Millis now) {
    if (auto_ || !running_) return now >= lidBusy_ ? Button::power : Button::none;
    if (!airOut_) return Button::direction;
    if (!lidOpen_) return now >= lidBusy_ ? Button::lid : Button::none;
    if (cal_.slower > 0) return cal_.slower--, Button::slower;
    if (cal_.speed > 10) {  // back to where Manual starts
        if (speed_ > target_.speed) return Button::slower;
        cal_.on = false;
        calibration_ = cal_.c;
        return Button::none;
    }
    if (!cal_.speed) {
        if (!settled(now)) return Button::none;
        cal_.speed = 1, cal_.from = now;
    }
    if (now < cal_.from + kMeasureFrom) return Button::none;
    if (now < cal_.from + kMeasureFrom + kMeasureFor) {
        cal_.volts += last_.volts, cal_.amps += last_.amps, cal_.n++;
        return Button::none;
    }
    const double volts = cal_.volts / cal_.n, amps = cal_.amps / cal_.n;
    if (cal_.speed == 1) cal_.c.volts = volts;
    cal_.c.amps[cal_.speed] = amps * cal_.c.volts / volts;
    cal_.volts = cal_.amps = 0, cal_.n = 0;
    cal_.from = now;
    if (cal_.speed++ < 10) return Button::faster;
    speed_ = 10;
    return Button::none;
}

/// The step after the one under way, if there is one: at the board before it's needed, so the pause between is the
/// board's, not a message's. Anything else waits until what's under way is done.
Press Controller::nextAhead(Millis now) {
    const bool up = sent_.button == Button::faster;
    if (!takesAhead_ || !taken_ || ahead_.button != Button::none || (!up && sent_.button != Button::slower)) return {};
    if (!busy_ || resync_ || cal_.on || target_.mode != mode() || airOut_ != target_.airOut || now < readyAt_)
        return {};
    if (timerOn_ && now >= timerEnd_) return {};
    if (auto_ ? !fanTemp_.has_value() : !running_) return {};
    const int then = (auto_ ? *fanTemp_ : speed_) + (up ? 1 : -1), want = auto_ ? wantedTemp_ : target_.speed;
    if (then == want) return {};
    ahead_ = {++number_, then < want ? Button::faster : Button::slower}, aheadTaken_ = false;
    return ahead_;
}

Press Controller::next(Millis now) {
    clock(now);
    if (!reachable(now)) {
        // Given up: nothing moves later by surprise. (A press already sent is settled by the next report.)
        if (busy_ || check_ != Button::none) giveUp("fan not responding", now);
        check_ = Button::none, stop_ = {};
        return {};
    }
    if (sent_.button != Button::none) return nextAhead(now);
    if (!checked(now)) return {};
    if (now < readyAt_) return {};
    watch(now);
    if (odd_) return {};  // something's different: see what first
    if (timerOn_ && now >= timerEnd_ && !timerOff_) {
        if (shown() != Mode::manual) stopTimer();
        else aim(), timerOff_ = true, retryAt_ = 0;
    }
    if (timerOff_ && now >= retryAt_ && !(busy_ && target_.mode == Mode::off)) {
        if (mode() == Mode::off) stopTimer();
        else target_.mode = Mode::off, busy_ = true, resync_ = 0, cal_.on = false, tries_ = 0;
    }
    if (!busy_) return {};
    const Button b = plan(now);
    if (b == Button::none) return {};
    sent_ = {++number_, b}, taken_ = false;
    sentAt_ = now;
    if (b != Button::lid && (b != Button::power || auto_ || running_)) stop_ = {};
    if (pressesLid(b)) {
        lidBusy_ = now + kLidMoves + (b == Button::hold ? 3500 : 0);
        settleAt_ = std::max(settleAt_, lidBusy_ + kSecond);
        lidSeen_ = false, lidBlind_ = !last_.peak;
    }
    return sent_;
}

}  // namespace hub::fan
