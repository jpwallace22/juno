#pragma once

/// The Waveshare's CH422G IO expander: the LCD's reset, the backlight, and the touch controller's
/// reset sit on its outputs. Waveshare build only.
namespace hub::expander {

void begin();               // outputs on; LCD held in reset, backlight off
void releaseLcdReset();     // after begin(): LCD out of reset (wait ~100 ms before driving it)
void backlight(bool on);

}  // namespace hub::expander
