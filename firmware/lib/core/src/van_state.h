#pragma once
#include <cstdint>
#include <optional>

#include "bthome.h"
#include "core_time.h"
#include "fan.h"
#include "heater_target.h"
#include "mopeka.h"
#include "readings.h"
#include "redodo.h"
#include "starlink.h"
#include "usage.h"
#include "velit.h"
#include "victron.h"

namespace hub {

/// The new hub's own sensors (Waveshare build): SCD41 on the I2C socket.
struct Air {
    int co2Ppm = 0;
    double tempC = 0, humidityPercent = 0;  // the sensor's own, warmed by the board behind it
};

/// MPU-6050 gravity vector in g, board axes, averaged over ~1 s. Levelling ("Set level") comes later.
struct Tilt {
    double x = 0, y = 0, z = 0;
};

/// How far the van leans from the level the hub was told about ("tilt zero"), in degrees, along the
/// board's axes as mounted (Y down, on the back of the screen): `x` left to right across the screen
/// (+: its right side up), `z` straight through the wall (+: the wall side up).
struct Lean {
    double x = 0, z = 0;
};
Lean leanFrom(const Tilt& level, const Tilt& now);
/// A reading the van could give: at rest the sensor feels about 1 g (0.8-1.2 allows for bumps).
bool plausible(const Tilt& t);

/// The latest reading from every device, with when it arrived (0 = never).
struct VanState {
    std::optional<juno::redodo::Reading> battery;
    Millis batteryAt = 0;
    std::optional<readings::RunsOut> runsOut;  // insights.cpp, once a minute; empty: it can't say

    std::optional<juno::victron::Solar> solar;
    Millis solarAt = 0;

    std::optional<juno::velit::Status> heater;
    std::optional<juno::velit::Sensors> heaterSensors;
    Millis heaterAt = 0;
    HeaterWant heaterWant;  // what it's being asked for and doesn't show yet

    std::optional<juno::mopeka::Reading> propane;  // latest, any quality
    Millis propaneAt = 0;
    std::optional<double> propaneTrustedMM;  // latest reading with ≥ 2 stars
    Millis propaneTrustedAt = 0;

    std::optional<juno::bthome::Reading> fridge;
    Millis fridgeAt = 0;

    std::optional<juno::starlink::Summary> dish;
    Millis dishAt = 0;
    Millis dishWattsAt = 0;  // its watts, dropouts and packet loss are read less often than the rest
    /// The hub can't reach the dish (`dish` is then empty): shown as "Offline". Not a dish state, because a known
    /// state in the history means the dish was on (the "on for 24 h" notification).
    bool dishLost = false;

    std::optional<usage::Month> usage;  // Space Beam's data this billing month, as Starlink counts it
    Millis usageAt = 0;
    bool signInEnded = false;  // Starlink no longer takes the saved sign-in: the figure stays, and gets old

    std::optional<fan::View> fan;
    Millis fanAt = 0;

    std::optional<Air> air;
    Millis airAt = 0;

    std::optional<Tilt> tilt;
    std::optional<Tilt> tiltMean,
        tiltSteady;  // the last 30 s averaged, and that held through people moving (leveling.h)
    Millis tiltAt = 0;
};

/// Whole seconds since `at`; -1 if never.
inline int64_t ageS(Millis at, Millis now) {
    if (!at) return -1;
    return now > at ? int64_t((now - at) / kSecond) : 0;
}

}  // namespace hub
