#include "glance.h"

#include <algorithm>
#include <cmath>

#include "readings.h"

namespace hub {

namespace {
struct Writer {
    std::array<uint8_t, kGlanceSize>& b;
    void u8(size_t at, int v) { b[at] = uint8_t(std::clamp(v, 0, 255)); }
    void i8(size_t at, int v) { b[at] = uint8_t(int8_t(std::clamp(v, -128, 127))); }
    void u16(size_t at, int64_t v) {
        const uint16_t x = uint16_t(std::clamp<int64_t>(v, 0, 0xFFFF));
        b[at] = x & 0xFF, b[at + 1] = x >> 8;
    }
    void i16(size_t at, int64_t v) {
        const uint16_t x = uint16_t(int16_t(std::clamp<int64_t>(v, -32768, 32767)));
        b[at] = x & 0xFF, b[at + 1] = x >> 8;
    }
    void u32(size_t at, uint32_t x) {
        for (int i = 0; i < 4; i++) b[at + i] = (x >> (8 * i)) & 0xFF;
    }
    /// Seconds since `at`, capped at 0xFFFE; 0xFFFF if never.
    void age(size_t pos, Millis at, Millis now) {
        const int64_t a = ageS(at, now);
        u16(pos, a < 0 ? 0xFFFF : std::min<int64_t>(a, 0xFFFE));
    }
};
}  // namespace

std::array<uint8_t, kGlanceSize> encodeGlance(const VanState& v, Millis now, uint32_t unixNow, GlanceFlags f,
                                              const PropaneTank& tank) {
    std::array<uint8_t, kGlanceSize> b{};
    Writer w{b};
    w.u8(0, kGlanceVersion);
    w.u32(1, unixNow);

    if (v.battery) {
        w.u8(5, v.battery->socPercent);
        w.u16(6, std::lround(v.battery->volts * 100));
        w.i16(8, std::lround(v.battery->amps * 10));
        w.age(10, v.batteryAt, now);
    } else {
        w.age(10, 0, now);
    }

    if (v.heater) {
        const auto& h = *v.heater;
        w.u8(12, h.machineState);
        w.u8(13, (h.isOn() ? 1 : 0) | (h.thermostatMode ? 2 : 0) | (h.fahrenheit ? 4 : 0));
        w.u8(14, h.setTemp);
        w.i8(15, v.heaterSensors ? v.heaterSensors->roomTemp.value_or(-128) : -128);
        w.age(16, v.heaterAt, now);
    } else {
        w.age(16, 0, now);
    }

    if (v.fridge && v.fridge->temperatureC) {
        w.i16(18, std::lround((*v.fridge->temperatureC * 9 / 5 + 32) * 10));
        w.age(20, v.fridgeAt, now);
    } else {
        w.age(20, 0, now);
    }

    if (v.propaneTrustedMM) {
        w.u8(22, int(std::lround(tank.fraction(*v.propaneTrustedMM) * 100)));
        w.age(23, v.propaneTrustedAt, now);
    } else {
        w.age(23, 0, now);
    }

    if (v.solar && v.solar->pvW) {
        w.u16(25, *v.solar->pvW);
        w.age(27, v.solarAt, now);
    } else {
        w.age(27, 0, now);
    }

    w.u8(29, v.battery ? 1 + int(readings::batteryLevel(v.battery->socPercent)) : 0);
    w.u8(30, (f.serverConnected ? 1 : 0) | (f.watching ? 2 : 0));

    if (v.fan) {
        w.u8(31, (v.fan->mode != fan::Mode::off ? 1 : 0) | (v.fan->busy ? 2 : 0));
        w.age(32, v.fanAt, now);
    } else {
        w.age(32, 0, now);
    }
    return b;
}

}  // namespace hub
