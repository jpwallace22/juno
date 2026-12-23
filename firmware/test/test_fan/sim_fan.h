#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

#include "fan.h"

/// A MaxxFan Deluxe 7500K as its manual describes it (sources: docs/FAN-PLAN.md), the board on its wall
/// port, and the hub's controller driving both on a simulated clock. Where the manual is silent, the
/// assumption is marked "assumed" and is on the plan's list to check on the real fan.
namespace sim {

using namespace hub;
using fan::Button;
using fan::Mode;

struct Fan {
    bool autoOn = false, on = false, lidOpen = false, airOut = true;
    int speed = 5;         // it starts at its last speed (assumed)
    int setTemp = 78;
    double cabinF = 90;
    double volts = 13.2;
    Millis pausedUntil = 0, startsAt = 0;
    int ignore = 0;        // drop this many presses
    int presses = 0, lidPresses = 0;
    Millis lidMovesUntil = 0;
    bool pressedDuringLid = false;  // power, lid or Auto while the lid was still moving

    bool turning(Millis now) const { return on && now >= pausedUntil && now >= startsAt; }

    void moveLid(bool open, Millis now) {
        if (open != lidOpen) lidMovesUntil = now + 7 * kSecond;
        lidOpen = open;
    }
    void thermostat(Millis now) {  // Auto: runs while warmer than set, faster the warmer; else lid closed, stopped
        if (!autoOn) return;
        const bool want = cabinF > setTemp;
        if (want && !on) startsAt = now + 2 * kSecond;
        on = want;
        moveLid(want, now);
        if (want) speed = std::clamp(1 + int((cabinF - setTemp) / 2), 1, 10);
    }
    void press(Button b, Millis now) {
        presses++;
        if (ignore > 0) return void(ignore--);
        if ((b == Button::power || b == Button::lid || b == Button::automatic) && now < lidMovesUntil) pressedDuringLid = true;
        switch (b) {
            case Button::power:  // toggles; the lid follows. Leaves Auto, off
                if (autoOn || on) autoOn = on = false, moveLid(false, now);
                else on = true, startsAt = now + 2 * kSecond, moveLid(true, now);
                break;
            case Button::faster:
            case Button::slower: {
                const int d = b == Button::faster ? 1 : -1;
                if (autoOn) setTemp = std::clamp(setTemp + d, 29, 99), thermostat(now);
                else if (on) speed = std::clamp(speed + d, 1, 10);
                break;
            }
            case Button::direction:
                if (on || autoOn) airOut = !airOut, pausedUntil = now + 2 * kSecond;
                break;
            case Button::hold: setTemp = 78; [[fallthrough]];
            case Button::automatic:
                if (!autoOn) autoOn = true, airOut = true;
                thermostat(now);
                break;
            case Button::lid:
                lidPresses++;
                if (!autoOn) moveLid(!lidOpen, now);
                break;
            case Button::none: break;
        }
    }
    void powerCut() { autoOn = on = false, setTemp = 78; }  // the lid stays where it is

    double amps(Millis now) const {
        static const double watts[11] = {0.1, 3, 5, 8, 12, 17, 23, 30, 38, 47, 57};
        return watts[turning(now) ? speed : 0] / 13.2 * (volts / 13.2);
    }
    Mode mode() const { return autoOn ? Mode::automatic : on ? Mode::manual : lidOpen ? Mode::vent : Mode::off; }
};

inline fan::Calibration calibrated() {
    fan::Calibration c;
    Fan f;
    f.on = true;
    c.volts = f.volts;
    for (int s = 1; s <= 10; s++) f.speed = s, c.amps[s] = f.amps(kMinute);
    return c;
}

struct Board {
    uint32_t boot = 1, lastPress = 0;
    bool powerCut = false;
    std::optional<fan::Press> holding;
    Millis until = 0, downUntil = 0;
    bool acted = false;
};

/// All of it together, in 100 ms steps.
struct Van {
    Fan f;
    Board b;
    fan::Controller hub;
    Millis now = kMinute;
    bool link = true;
    bool deaf = false;  // its reports aren't heard, though presses still get through
    Millis lastReport = 0;

    explicit Van(fan::Saved s = start()) : hub(s) {}

    /// Set up before: calibrated, thermostat known.
    static fan::Saved start() {
        fan::Saved s;
        s.fanTemp = 78;
        s.calibration = calibrated();
        return s;
    }

    bool up() const { return link && now >= b.downUntil; }

    void step() {
        now += 100;
        f.thermostat(now);
        if (b.holding && now >= b.downUntil) {
            // A tap acts as it goes down; holding Auto acts at 3 s.
            const bool hold = b.holding->button == Button::hold;
            if (!b.acted && (!hold || now + 500 >= b.until)) f.press(b.holding->button, now), b.acted = true;
            if (now >= b.until) b.lastPress = b.holding->number, b.holding.reset();
        }
        if (up() && !deaf && now - lastReport >= 500) {
            lastReport = now;
            hub.report({f.volts, f.amps(now), f.autoOn, b.boot, b.lastPress, b.powerCut}, now);
        }
        const fan::Press p = hub.next(now);
        if (p.button == Button::none) return;
        if (!up() || b.holding) return hub.notSent(p.number, now);
        b.holding = p, b.acted = false;
        b.until = now + (p.button == Button::hold ? 3500 : 200);
        if (p.button != Button::hold) f.press(p.button, now), b.acted = true;
    }
    void run(Millis ms) {
        for (const Millis end = now + ms; now < end;) step();
    }
    fan::Answer ask(const fan::Request& q) { return hub.request(q, now); }
    fan::Answer ask(Mode m) {
        fan::Request q;
        q.mode = m;
        return ask(q);
    }
    /// Runs until the controller is done, then long enough for a stray press to show.
    bool finish(Millis limit = 2 * kMinute) {
        const Millis end = now + limit;
        do step();
        while (now < end && hub.view(now).busy);
        const bool done = !hub.view(now).busy;
        run(8 * kSecond);
        return done && !hub.view(now).busy;
    }
    void boardRestart() { b = {b.boot + 1, 0, false, std::nullopt, 0, now + kSecond, false}; }
    void powerCut() {
        f.powerCut();
        b = {b.boot + 1, 0, true, std::nullopt, 0, now + 2 * kSecond, false};
    }
    void hubRestart(int awayS = 10) {
        const fan::Saved s = hub.saved(now);
        const int presses = f.presses;
        for (int i = 0; i < awayS * 10; i++) {  // the fan and board carry on without it
            now += 100, f.thermostat(now);
            if (b.holding && !b.acted && now + 500 >= b.until) f.press(b.holding->button, now), b.acted = true;
            if (b.holding && now >= b.until) b.lastPress = b.holding->number, b.holding.reset();
        }
        (void)presses;
        hub = fan::Controller(s, awayS);
    }
};

}  // namespace sim
