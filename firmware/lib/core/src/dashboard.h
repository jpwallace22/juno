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

/// Readings older than this are shown greyed, with their age.
constexpr int64_t kDashboardStaleS = 5 * 60;

/// The propane tank, as Juno models it (JunoKit Mopeka.Tank): a 10 lb vertical tank, straight-sided.
/// The full mark is Juno's estimate until the measured one moves to the hub with settings
/// (HUB-FIRST phase 2).
constexpr double kPropaneEmptyMM = 38, kPropaneFullMM = 250, kPropaneCapacityLb = 10.5;

/// CO2 in plain words: "Fresh", "Good", "Stuffy", "Poor", "Bad". Outdoor air is ~420 ppm; above ~1000
/// most people find a room stuffy, and above ~2000 it brings headaches and drowsiness.
const char* airWord(int co2Ppm);

Dashboard makeDashboard(const VanState& v, Millis now);

}  // namespace hub
