#ifdef HUB_BOARD_WAVESHARE
#include "expander.h"

#include <Arduino.h>
#include <Wire.h>

#include "i2c.h"

namespace hub::expander {

namespace {
// No register byte: each register is its own I2C address. 0x24 = settings (bit 0: IO0-7 are
// outputs); 0x38 = the IO0-7 levels. EXIO5 low keeps the USB port (high selects CAN).
constexpr uint8_t kSettings = 0x24, kOutputs = 0x38;
constexpr uint8_t TP_RST = 1 << 1, BL = 1 << 2, LCD_RST = 1 << 3, SD_CS = 1 << 4;

uint8_t outputs = TP_RST | SD_CS;  // touch out of reset, SD card deselected, LCD in reset, backlight off

void write(uint8_t reg, uint8_t v) {
    auto l = i2c::lock();
    Wire.beginTransmission(reg);
    Wire.write(v);
    Wire.endTransmission();
}

void set(uint8_t bit, bool on) {
    outputs = on ? (outputs | bit) : (outputs & ~bit);
    write(kOutputs, outputs);
}
}  // namespace

void begin() {
    i2c::begin();
    write(kSettings, 0x01);
    write(kOutputs, outputs);
    delay(10);
}

void releaseLcdReset() { set(LCD_RST, true); }
void backlight(bool on) { set(BL, on); }

}  // namespace hub::expander
#endif
