#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

#include "fan.h"

/// A MaxxFan Deluxe 7500K as its manual describes it (sources: docs/HUB.md, "Roof fan"), the board on its wall
/// port, and the hub's controller driving both on a simulated clock. Where the manual is silent, the
/// assumption is marked "assumed" and is on the plan's list to check on the real fan. What it draws, and when,
/// is from the real one (recorded 2026-12-23).
namespace sim {

using namespace hub;
using fan::Button;
using fan::Mode;

struct Fan {
    bool autoOn = false, on = false, lidOpen = false, airOut = true;
    int speed = 5;  // it starts at its last speed (assumed)
    int setTemp = 78;
    double cabinF = 90;
    double volts = 13.2;
    Millis pausedUntil = 0, startsAt = 0;
    int ignore = 0;  // drop this many presses
    int skip = 0;    // after letting this many through
    int presses = 0, lidPresses = 0;
    Millis lidMovesUntil = 0, slowedAt = -kMinute, spunAt = -kMinute;
    bool lidOpening = false;
    Millis lidMovesFrom = 0;
    Millis lidClosing = 0;          // how long it has spent closing, in all
    bool pressedDuringLid = false;  // power, lid or Auto while the lid was still moving, but to open it again

    bool turning(Millis now) const { return on && now >= pausedUntil && now >= startsAt; }

    void moveLid(bool open, Millis now) {
        if (open == lidOpen) return;
        // Part way it turns round: 2 s, and back the way it came (recorded 2026-12-23).
        const bool moving = now < lidMovesUntil;
        const Millis takes = moving ? std::min<Millis>(now - lidMovesFrom + 2 * kSecond, 7 * kSecond) : 7 * kSecond;
        if (!lidOpening && lidMovesFrom) lidClosing += std::min(now, lidMovesUntil) - lidMovesFrom;
        lidMovesFrom = now, lidMovesUntil = now + takes, lidOpening = open;
        lidOpen = open;
    }
    void thermostat(Millis now) {  // Auto: runs while warmer than set, faster the warmer; else lid closed, stopped
        if (!autoOn) return;
        const bool want = cabinF > setTemp;
        if (want && !on) startsAt = spunAt = now + 2 * kSecond;
        on = want;
        moveLid(want, now);
        if (want) speed = std::clamp(1 + int((cabinF - setTemp) / 2), 1, 10);
    }
    void press(Button b, Millis now) {
        presses++;
        if (skip > 0) skip--;
        else if (ignore > 0) return void(ignore--);
        const bool reopens = !lidOpening && !autoOn && (b == Button::lid || (b == Button::power && !on));
        if ((b == Button::power || b == Button::lid || b == Button::automatic) && now < lidMovesUntil && !reopens)
            pressedDuringLid = true;
        switch (b) {
            case Button::power:  // toggles; the lid follows. Leaves Auto, off
                if (autoOn || on) autoOn = on = false, moveLid(false, now);
                else on = true, startsAt = spunAt = now + 2 * kSecond, moveLid(true, now);
                break;
            case Button::faster:
            case Button::slower: {
                const int d = b == Button::faster ? 1 : -1;
                if (autoOn) setTemp = std::clamp(setTemp + d, 29, 99), thermostat(now);
                else if (on) {
                    if (d < 0 && speed > 1) slowedAt = now;
                    speed = std::clamp(speed + d, 1, 10);
                }
                break;
            }
            case Button::direction:
                if (on || autoOn) airOut = !airOut, pausedUntil = spunAt = now + 5 * kSecond;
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
        static const double steady[11] = {0.025, 0.12, 0.28, 0.52, 0.84, 1.2, 1.5, 1.82, 2.3, 2.8, 3.3};
        double a = steady[turning(now) ? speed : 0];
        if (turning(now)) {
            if (now - slowedAt < 4 * kSecond) a *= 0.4 + 0.6 * double(now - slowedAt) / (4 * kSecond);  // coasting
            if (now - spunAt < 4 * kSecond) a *= 2.7 - 1.7 * double(now - spunAt) / (4 * kSecond);      // starting
        }
        if (now < lidMovesUntil)
            a += lidMovesUntil - now > 1500 ? 0.17 : lidMovesUntil - now > 400 ? (lidOpening ? 1.45 : 0.75) : 0;
        return a * (volts / 13.2);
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
    bool queues = true;  // false: a board from before it took one step in advance
    std::optional<fan::Press> ahead;
    bool peaks = true;  // false: a board from before it reported them
    double peak = 0;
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

    struct {
        uint32_t press = 0;
        bool light = false;
        double amps = 0;
    } told;
    bool up() const { return link && now >= b.downUntil; }

    void step() {
        now += 100;
        f.thermostat(now);
        if (now >= b.downUntil) pressing();
        b.peak = std::max(b.peak, f.amps(now));
        // As the real board: every second, or at once (its sensor averages 0.3 s) when a press is done, the light changes
        // or the draw does (fan-board news.h).
        const double amps = f.amps(now);
        const bool pressed = b.lastPress != told.press || f.autoOn != told.light;
        const bool drew =
            now - lastReport >= 300 && std::fabs(amps - told.amps) >= std::max(0.05, std::fabs(told.amps) / 10);
        if (up() && !deaf && (now - lastReport >= 1000 || pressed || drew)) {
            told = {b.lastPress, f.autoOn, amps};
            lastReport = now;
            hub.report({f.volts, f.amps(now), f.autoOn, b.boot, b.lastPress, b.powerCut,
                        b.peaks ? std::optional(b.peak) : std::nullopt},
                       now);
            b.peak = 0;
        }
        const fan::Press p = hub.next(now);
        if (p.button == Button::none) return;
        sent++;
        if (!up()) return hub.notSent(p.number, now);
        if (b.holding) {
            const bool steps = isStep(p.button) && isStep(b.holding->button);
            if (!b.queues || !steps || b.ahead) return refused++, hub.notSent(p.number, now, true);
            b.ahead = p;
        } else {
            start(p);
        }
        hub.taken(p.number);
    }
    int sent = 0, refused = 0;  // by the board: busy
    static bool isStep(Button x) { return x == Button::faster || x == Button::slower; }
    void start(const fan::Press& p) {
        b.holding = p, b.acted = false;
        b.until = now + (p.button == Button::hold ? 3500 : 200);
        if (p.button != Button::hold) f.press(p.button, now), b.acted = true;
    }
    /// The board's own buttons, connected or not. A tap acts as it goes down; holding Auto acts at 3 s.
    void pressing() {
        if (!b.holding) return;
        if (!b.acted && now + 500 >= b.until) f.press(b.holding->button, now), b.acted = true;
        if (now < b.until) return;
        b.lastPress = b.holding->number, b.holding.reset();
        if (b.ahead) start(*b.ahead), b.ahead.reset();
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
        run(20 * kSecond);
        return done && !hub.view(now).busy;
    }
    void boardRestart() { blank(false, kSecond); }
    void blank(bool cut, Millis down) {
        Board fresh;
        fresh.boot = b.boot + 1, fresh.powerCut = cut, fresh.downUntil = now + down, fresh.peaks = b.peaks,
        fresh.queues = b.queues;
        b = fresh;
    }
    void powerCut() {
        f.powerCut();
        blank(true, 2 * kSecond);
    }
    void hubRestart(int awayS = 10) {
        const fan::Saved s = hub.saved(now);
        const int presses = f.presses;
        for (int i = 0; i < awayS * 10; i++) {  // the fan and board carry on without it
            now += 100, f.thermostat(now);
            pressing();
        }
        (void)presses;
        hub = fan::Controller(s, awayS);
    }
};

}  // namespace sim
