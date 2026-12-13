#ifdef HUB_BOARD_WAVESHARE
#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "console.h"
#include "i2c.h"

namespace hub::touch {

namespace {
constexpr uint8_t kAddr = 0x5D;
// GT911 registers (16-bit addresses, sent high byte first).
constexpr uint16_t kProductId = 0x8140;  // "911"
constexpr uint16_t kStatus = 0x814E;     // bit 7: new data; bits 0-3: touch count. Write 0 when read
constexpr uint16_t kPoint1 = 0x814F;     // id, x lo, x hi, y lo, y hi, size lo, size hi, reserved

bool present = false;
bool down = false;
int lastX = 0, lastY = 0;

bool readRegs(uint16_t reg, uint8_t* out, size_t n) {
    Wire.beginTransmission(kAddr);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(kAddr, uint8_t(n)) != n) return false;
    for (size_t i = 0; i < n; i++) out[i] = Wire.read();
    return true;
}

void writeReg(uint16_t reg, uint8_t v) {
    Wire.beginTransmission(kAddr);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    Wire.write(v);
    Wire.endTransmission();
}
}  // namespace

bool begin() {
    auto l = i2c::lock();
    // Probe first: a failed read on an absent device can leave Arduino's I2C driver stuck.
    Wire.beginTransmission(kAddr);
    if (Wire.endTransmission() != 0) return void(console.printf("touch: no controller at 0x5D\n")), false;
    uint8_t id[4] = {};
    if (!readRegs(kProductId, id, 4)) return void(console.printf("touch: no answer\n")), false;
    console.printf("touch: GT%c%c%c\n", id[0], id[1], id[2]);
    present = true;
    return true;
}

bool read(int& x, int& y) {
    if (!present) return false;
    auto l = i2c::lock();
    uint8_t status = 0;
    if (!readRegs(kStatus, &status, 1)) return down;
    if (status & 0x80) {  // a new report: otherwise keep the last state
        const int points = status & 0x0F;
        uint8_t p[8];
        if (points > 0 && readRegs(kPoint1, p, sizeof p)) {
            lastX = p[1] | p[2] << 8;
            lastY = p[3] | p[4] << 8;
            down = true;
        } else {
            down = false;
        }
        writeReg(kStatus, 0);
    }
    x = lastX, y = lastY;
    return down;
}

}  // namespace hub::touch
#endif
