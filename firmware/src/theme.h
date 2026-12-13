#pragma once
// The hub screen's colours: Juno's dark theme, copied from Juno/Theme.swift (the `dark:` values).
// Keep the two in step: change a colour there, change it here.
#include <lvgl.h>

namespace hub::theme {

inline lv_color_t background() { return lv_color_hex(0x1B2418); }
inline lv_color_t card() { return lv_color_hex(0x253021); }
inline lv_color_t cardEdge() { return lv_color_hex(0x34422D); }
inline lv_color_t ink() { return lv_color_hex(0xF2EBDD); }
inline lv_color_t muted() { return lv_color_hex(0xA3AD97); }
inline lv_color_t track() { return lv_color_hex(0x34422D); }

// Each device's colour (the app's card tints).
inline lv_color_t forest() { return lv_color_hex(0x93B26C); }   // battery
inline lv_color_t mustard() { return lv_color_hex(0xE6B24A); }  // solar
inline lv_color_t apricot() { return lv_color_hex(0xF19B66); }  // heater
inline lv_color_t glacier() { return lv_color_hex(0x8DBBCB); }  // fridge
inline lv_color_t dusk() { return lv_color_hex(0xA99BD1); }     // Starlink
inline lv_color_t teak() { return lv_color_hex(0xC99555); }     // propane
inline lv_color_t rust() { return lv_color_hex(0xE0735A); }     // faults, warnings

}  // namespace hub::theme
