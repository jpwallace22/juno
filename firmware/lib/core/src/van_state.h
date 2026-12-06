#pragma once
#include <cstdint>
#include <optional>

#include "bthome.h"
#include "core_time.h"
#include "mopeka.h"
#include "redodo.h"
#include "starlink.h"
#include "velit.h"
#include "victron.h"

namespace hub {

/// The latest reading from every device, with when it arrived (0 = never).
struct VanState {
    std::optional<juno::redodo::Reading> battery;
    Millis batteryAt = 0;

    std::optional<juno::victron::Solar> solar;
    Millis solarAt = 0;

    std::optional<juno::velit::Status> heater;
    std::optional<juno::velit::Sensors> heaterSensors;
    Millis heaterAt = 0;

    std::optional<juno::mopeka::Reading> propane;  // latest, any quality
    Millis propaneAt = 0;
    std::optional<double> propaneTrustedMM;         // latest reading with ≥ 2 stars
    Millis propaneTrustedAt = 0;

    std::optional<juno::bthome::Reading> fridge;
    Millis fridgeAt = 0;

    std::optional<juno::starlink::Summary> dish;
    Millis dishAt = 0;
};

/// Whole seconds since `at`; -1 if never.
inline int64_t ageS(Millis at, Millis now) {
    if (!at) return -1;
    return now > at ? int64_t((now - at) / kSecond) : 0;
}

}  // namespace hub
