#include "log.h"
#include "sensors.h"

#include <Arduino.h>
#include <Wire.h>

#include <cmath>
#include <mutex>

#include "console.h"
#include "i2c.h"
#include "leveling.h"
#include "readings.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

namespace hub::sensors {

namespace {
constexpr uint8_t kSCD41 = 0x62, kMPU = 0x68;
constexpr Millis kAirEvery = 5 * kSecond;  // the SCD41 measures every 5 s
constexpr Millis kTiltEvery = 100;         // 10 samples, averaged into one reading a second

bool scdOK = false, mpuOK = false;
Millis lastAir = 0, lastTilt = 0;
double sumX = 0, sumY = 0, sumZ = 0;
int samples = 0;
SteadyTilt steady;  // what the Level page goes by

// Probe before talking: with Arduino 3.x's I2C driver, a failed read on an absent device can leave
// later transfers failing.
bool present(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

// ---- SCD41: 16-bit commands; every 16-bit word read back carries a CRC-8 (poly 0x31, init 0xFF).

uint8_t crc8(const uint8_t* d) {
    uint8_t crc = 0xFF;
    for (int i = 0; i < 2; i++) {
        crc ^= d[i];
        for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
    }
    return crc;
}

bool scdCommand(uint16_t cmd) {
    Wire.beginTransmission(kSCD41);
    Wire.write(cmd >> 8);
    Wire.write(cmd & 0xFF);
    return Wire.endTransmission() == 0;
}

bool scdRead(uint16_t cmd, uint16_t* words, int n) {
    if (!scdCommand(cmd)) return false;
    delay(1);
    if (Wire.requestFrom(kSCD41, uint8_t(n * 3)) != n * 3) return false;
    for (int i = 0; i < n; i++) {
        uint8_t b[3] = {uint8_t(Wire.read()), uint8_t(Wire.read()), uint8_t(Wire.read())};
        if (crc8(b) != b[2]) return false;
        words[i] = (b[0] << 8) | b[1];
    }
    return true;
}

void scdBegin() {
    if (!present(kSCD41)) return void(log::warn("sensors: no CO2 sensor at 0x62"));
    scdCommand(0x3F86);  // stop periodic measurement, in case it was left running
    delay(500);
    scdOK = scdCommand(0x21B1);  // start periodic measurement
    if (scdOK) console.printf("sensors: CO2 sensor measuring\n");
    else log::warn("sensors: CO2 sensor didn't start");
}

void readAir() {
    uint16_t ready, m[3];
    if (!scdRead(0xE4B8, &ready, 1) || (ready & 0x07FF) == 0) return;  // no new reading yet
    if (!scdRead(0xEC05, m, 3)) return;
    Air a;
    a.co2Ppm = m[0];
    a.tempC = -45 + 175.0 * m[1] / 65535;
    a.humidityPercent = 100.0 * m[2] / 65535;
    std::lock_guard<std::mutex> lock(stateMu);
    state.air = a;
    state.airAt = nowMs();
}

// ---- MPU-6050: accelerometer only, ±2 g (16384 per g).

bool mpuWrite(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(kMPU);
    Wire.write(reg);
    Wire.write(v);
    return Wire.endTransmission() == 0;
}

bool mpuRead(uint8_t reg, uint8_t* out, int n) {
    Wire.beginTransmission(kMPU);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(kMPU, uint8_t(n)) != n) return false;
    for (int i = 0; i < n; i++) out[i] = Wire.read();
    return true;
}

void mpuBegin() {
    if (!present(kMPU)) return void(log::warn("sensors: no tilt sensor at 0x68"));
    mpuOK = mpuWrite(0x6B, 0x00);  // wake (it boots asleep)
    mpuWrite(0x1C, 0x00);          // ±2 g
    mpuWrite(0x1A, 0x06);          // strongest low-pass filter (~5 Hz): steadier at rest
    if (mpuOK) console.printf("sensors: tilt sensor on\n");
    else log::warn("sensors: tilt sensor didn't wake");
}

void sampleTilt() {
    uint8_t b[6];
    if (!mpuRead(0x3B, b, 6)) return;
    auto g = [&](int i) { return int16_t((b[i] << 8) | b[i + 1]) / 16384.0; };
    sumX += g(0), sumY += g(2), sumZ += g(4);
    if (++samples < 10) return;
    Tilt t{sumX / samples, sumY / samples, sumZ / samples};
    sumX = sumY = sumZ = 0;
    samples = 0;
    // At rest the sensor feels 1 g. Far from that (all zeros: the chip reset itself and went back to sleep)
    // the reading is meaningless: drop it and wake the chip again.
    if (!plausible(t)) {
        static Millis warned = 0;
        if (!warned || nowMs() - warned >= kMinute) {
            warned = nowMs();
            log::warn("sensors: tilt sensor read %.3f g (asleep or reset?): waking it again",
                      std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z));
        }
        mpuWrite(0x6B, 0x00), mpuWrite(0x1C, 0x00), mpuWrite(0x1A, 0x06);
        return;
    }
    // Held through people moving once the van is level (the plan needs no blocks); live while levelling.
    const std::optional<Tilt> level = settings::level();
    const std::optional<Tilt> shown = steady.shown();
    steady.add(t, level && shown && makeLevelPage(shown, level).plan.blocks == 0);
    std::lock_guard<std::mutex> lock(stateMu);
    state.tilt = t;
    state.tiltMean = steady.mean();
    state.tiltSteady = steady.shown();
    state.tiltAt = nowMs();
}
}  // namespace

void begin() {
    i2c::begin();
    auto l = i2c::lock();
    scdBegin();
    mpuBegin();
}

void poll() {
    const Millis now = nowMs();
    if (scdOK && now - lastAir >= kAirEvery) {
        lastAir = now;
        auto l = i2c::lock();
        readAir();
    }
    if (mpuOK && now - lastTilt >= kTiltEvery) {
        lastTilt = now;
        auto l = i2c::lock();
        sampleTilt();
    }
}

std::string describe() {
    const std::optional<Tilt> level = settings::level();  // before stateMu: settings has its own lock
    std::lock_guard<std::mutex> lock(stateMu);
    char buf[400];
    int n = 0;
    if (state.air)
        n += snprintf(buf + n, sizeof buf - n, "CO2 %d ppm  %.1f °C  %.0f %% RH", state.air->co2Ppm, state.air->tempC,
                      state.air->humidityPercent);
    else n += snprintf(buf + n, sizeof buf - n, "CO2 -");
    if (state.tilt) {
        n += snprintf(buf + n, sizeof buf - n, "   tilt %+.4f %+.4f %+.4f g", state.tilt->x, state.tilt->y,
                      state.tilt->z);
        if (level) {
            const Lean l = leanFrom(*level, *state.tilt);
            n += snprintf(buf + n, sizeof buf - n, "  (from level: x %+.1f°  z %+.1f°", l.x, l.z);
            if (state.tiltSteady) {
                const Lean st = vanLean(leanFrom(*level, *state.tiltSteady));
                const LevelPage pg = makeLevelPage(state.tiltSteady, level);
                const int* L = pg.plan.layers;
                n += snprintf(
                    buf + n, sizeof buf - n,
                    "; Level page: head %+.1f°  rear %+.1f°, blocks: driver front %d rear %d, passenger front %d rear %d",
                    st.x, st.z, L[driverFront], L[driverRear], L[passengerFront], L[passengerRear]);
            }
            snprintf(buf + n, sizeof buf - n, ")");
        } else {
            snprintf(buf + n, sizeof buf - n, "  (no level set: tilt zero)");
        }
    }
    return buf;
}

LevelPage levelPage() {
    const std::optional<Tilt> level = settings::level();  // before stateMu: settings has its own lock
    std::lock_guard<std::mutex> lock(stateMu);
    const bool now = readings::fresh(readings::Device::tilt, state.tiltAt, nowMs());
    return makeLevelPage(now ? state.tiltSteady : std::nullopt, level);
}

bool setLevel(const char* by) {
    std::optional<Tilt> t;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        t = state.tiltMean;  // the last 30 s, not one second of it
    }
    if (!t) return false;
    char json[80];
    snprintf(json, sizeof json, "{\"level\":[%.4f,%.4f,%.4f]}", t->x, t->y, t->z);
    return settings::edit(json, by);
}

}  // namespace hub::sensors
