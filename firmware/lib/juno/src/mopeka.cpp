#include "mopeka.h"

#include <cstdio>

namespace juno::mopeka {

std::optional<Reading> decode(const uint8_t* p, size_t n) {
    if (n != 10) return std::nullopt;
    switch (p[0]) {
        case 0x03:
        case 0x06:
        case 0x08:
        case 0x0C: break;  // Pro Check, Lippert, Pro+, Universal
        default: return std::nullopt;
    }
    Reading r;
    double rawTemp = p[2] & 0x7F;
    double rawLevel = ((p[4] << 8) | p[3]) & 0x3FFF;
    r.sensorType = p[0];
    r.batteryVolts = (p[1] & 0x7F) / 32.0;
    r.temperatureC = int(p[2] & 0x7F) - 40;
    r.levelMM = rawLevel * (0.573045 - 0.002822 * rawTemp - 0.00000535 * rawTemp * rawTemp);
    r.quality = p[4] >> 6;
    r.syncPressed = (p[2] & 0x80) != 0;
    snprintf(r.sensorID, sizeof r.sensorID, "%02X%02X%02X", p[5], p[6], p[7]);
    r.tiltX = int8_t(p[8]) / 1024.0;
    r.tiltY = int8_t(p[9]) / 1024.0;
    return r;
}

}  // namespace juno::mopeka
