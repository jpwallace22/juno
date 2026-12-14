#pragma once
#include <string>

#include "core_time.h"
#include "van_state.h"

/// What the hub's screen shows for each device, worked out from the state store. Plain data with no
/// drawing code: the screen page applies it, and the native tests check it. Every rule about what a
/// tile says or how it looks (stale, warning, never heard) lives here.
namespace hub {

/// How a value is coloured. The screen maps each to a colour.
enum class Tone { normal, dim, good, warn, bad };

struct Cell {
    std::string value;   // the big text
    std::string detail;  // the line under it
    Tone tone = Tone::dim;
};

struct Dashboard {
    Cell battery;
    std::string batteryVA;  // "13.29 V   -2.1 A"; empty if never heard
    Cell inside;            // the heater's room sensor (the reading Juno shows)
    Cell solar, heater, fridge, propane, starlink, air;
};


/// The propane tank, as Juno models it (JunoKit Mopeka.Tank): a 10 lb vertical tank, straight-sided.
/// The full mark comes from the hub's settings ("set as full"); 250 mm is Juno's estimate.
struct PropaneTank {
    double emptyMM = 38, fullMM = 250, capacityLb = 10.5;
    double fraction(double mm) const;  // 0–1
};

/// CO2 in plain words: "Fresh", "Good", "Stuffy", "Poor", "Bad". Outdoor air is ~420 ppm; above ~1000
/// most people find a room stuffy, and above ~2000 it brings headaches and drowsiness.
const char* airWord(int co2Ppm);

/// A reading that missed its schedule (readings::fresh) is shown greyed, with its age. `watching`: the
/// hub's mode, which sets the battery's, heater's and dish's schedules.
Dashboard makeDashboard(const VanState& v, Millis now, const PropaneTank& tank = {}, bool watching = false);

/// The heater page (tap the heater tile): readings on the left, controls on the right.
struct HeaterPage {
    Cell inside;          // room temperature: "87°"; greyed with its age when stale
    std::string state;    // "Running", "Standby", "fault 5"; "-" if never heard
    std::string supply;   // "13.3 V", or empty
    bool known = false;   // the heater has been heard: controls mean something
    bool on = false, thermostat = true, fahrenheit = true;
    bool coolingDown = false;  // after "Turn off": the fan runs on for a while
    int setTemp = 0, gear = 0;
};
HeaterPage makeHeaterPage(const VanState& v, Millis now, bool watching = false);

}  // namespace hub
