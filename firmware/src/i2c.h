#pragma once
#include <mutex>

/// The Waveshare's one I2C bus (GPIO8 SDA, GPIO9 SCL): the IO expander, the touch controller, and the
/// CO2 and tilt sensors on the socket. More than one task uses it (the main loop reads the sensors;
/// the screen task will read touch), so every transfer holds `i2c::lock()`.
namespace hub::i2c {

void begin();  // once, before anything on the bus
std::unique_lock<std::recursive_mutex> lock();

}  // namespace hub::i2c
