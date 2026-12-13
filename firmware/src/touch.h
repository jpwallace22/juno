#pragma once

/// The Waveshare's GT911 touch controller on the shared I2C bus (0x5D). One touch point; polled from
/// the screen task. Waveshare build only.
namespace hub::touch {

bool begin();  // false if the controller doesn't answer
/// Reads the current touch. Returns true if a finger is down, with its position in screen pixels.
bool read(int& x, int& y);

}  // namespace hub::touch
