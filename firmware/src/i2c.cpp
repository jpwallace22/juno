#ifdef HUB_BOARD_WAVESHARE
#include "i2c.h"

#include <Wire.h>

namespace hub::i2c {

namespace {
std::recursive_mutex mu;
bool started = false;
}  // namespace

void begin() {
    auto l = lock();
    if (started) return;
    Wire.begin(8, 9, 100000);  // 100 kHz: the sensors' leads run off the board
    started = true;
}

std::unique_lock<std::recursive_mutex> lock() { return std::unique_lock<std::recursive_mutex>(mu); }

}  // namespace hub::i2c
#endif
