#pragma once
#include <string>

#include "core_time.h"
#include "device_state.h"
#include "readings.h"
#include "sample.h"
#include "van_state.h"

/// What the hub's screen shows for each device, worked out from the state store. Plain data with no
/// drawing code: the screen page applies it, and the native tests check it. Every rule about what a
/// tile says or how it looks (stale, warning, never heard) lives here.
namespace hub {

/// How a value is coloured. The screen maps each to a colour.
enum class Tone { normal, good, warn, bad };

/// One card, in the design system's shape (docs/DESIGN.md): a value (big) with its unit (small, muted),
/// a detail line with two ends, the reading's age by a status dot, and a meter where the reading has one.
struct Cell {
    std::string value;              // "99", "Standby"; "–" never heard
    std::string unit;               // "%", "W"; empty if none
    std::string left, right;        // the detail line
    Tone rightTone = Tone::normal;  // the battery's: when it runs out
    bool endless = false;           // it doesn't: the endless sign, in `right`'s place
    std::string range;              // today's, beside the value. Battery: "62% to 99%"; inside: "high 71°\nlow 58°"
    std::string warning;            // a fault the device reports (readings.h): takes the detail line's place
    std::string age;                // only once stale: "4m", "3h", "2d"; empty while live or never heard
    Tone tone = Tone::normal;
    bool heard = false;
    bool stale = false;  // missed its schedule (readings::fresh): greyed, outlined dot, its age
    int meter = -1;      // 0–100, or -1: no meter
};

/// The heater's or the fan's card.
struct StateCard {
    DeviceState state;
    bool heard = false, stale = false;
    std::string age;  // only once stale
};

/// Space Beam's card: its state, with the data used beside it and the dish's readings under it.
struct SpaceBeamCard : StateCard {
    std::string used, limit;  // "37.6", "/ 300 GB"; both empty if not known, or if the word needs the room
    std::string left, right;  // "28 ms    6h 12m", "23 W"
};

struct Dashboard {
    Cell battery, inside, solar, fridge, propane, air;  // the air is a line in Inside
    StateCard heater, fan;
    SpaceBeamCard spaceBeam;
    Day day;  // the sparklines
};

/// The propane tank, as Juno models it (JunoKit Mopeka.Tank): a 10 lb vertical tank, straight-sided.
/// The full mark comes from the hub's settings ("set as full"); 250 mm is Juno's estimate.
struct PropaneTank {
    double emptyMM = 38, fullMM = 250, capacityLb = 10.5;
    double fraction(double mm) const;  // 0–1
};

/// A stale reading's age: "4m" (at least 1), "3h", "2d". Never seconds.
std::string ageText(int64_t s);
/// How long something has been on: "12m", "6h 12m", "2d 3h".
std::string onFor(double seconds);

/// Time to full or to empty, whichever way the amps go: "22m", "3h", "2d"; or "Full", "Steady".
/// Space Beam's state, for its card and its page.
StateCard spaceBeam(const VanState& v, Millis now);
/// "/ 300 GB", or "GB" on a plan with no limit.
std::string limitText(const usage::Month& m);

/// CO2 in plain words: "Fresh", "Good", "Stuffy", "Poor", "Bad". Outdoor air is ~420 ppm; above ~1000
/// most people find a room stuffy, and above ~2000 it brings headaches and drowsiness.
const char* airWord(int co2Ppm);

/// `day` (sample.h dayOf): the last 24 hours for the sparklines; the lows, highs and solar's total since midnight.
Dashboard makeDashboard(const VanState& v, Millis now, const PropaneTank& tank = {}, const Day& day = {});

/// The heater page (tap the heater tile): readings on the left, controls on the right.
struct HeaterPage {
    Cell inside;                 // room temperature, as on the dashboard
    Series insideDay;            // its sparkline
    juno::velit::Status status;  // what the box says is heaterState of this, with `want` on top
    HeaterWant want;             // asked for, by anyone, and not there yet
    std::string warning;         // the heater's own fault, in words
    std::string supply;          // "13.3 V", or empty
    bool known = false;          // the heater has been heard: controls mean something
    bool on = false, thermostat = true, fahrenheit = true;
    bool coolingDown = false;  // after "Turn off": the fan runs on for a while
    int setTemp = 0, gear = 0;
    int lowest = 0, highest = 0;  // where holding - or + stops; a tap goes on
    /// Holding goes on from `temp` in this direction.
    bool goesOn(int temp, int by) const { return by < 0 ? temp > lowest : temp < highest; }
};
HeaterPage makeHeaterPage(const VanState& v, Millis now, const Day& day = {});

}  // namespace hub
