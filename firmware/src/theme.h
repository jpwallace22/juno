#pragma once
// Generated from design/tokens.json by `task tokens` (docs/DESIGN.md). Edit that file, not this one.
// The hub screen's theme: Juno's dark colours, sizes, fonts (Nunito) and icons (Lucide).
#include <lvgl.h>

namespace hub::theme {

inline lv_color_t background() { return lv_color_hex(0x1B2418); }  // the screen
inline lv_color_t card() { return lv_color_hex(0x253021); }  // cards
inline lv_color_t cardEdge() { return lv_color_hex(0x34422D); }  // card edges, button fills
inline lv_color_t ink() { return lv_color_hex(0xF2EBDD); }  // values
inline lv_color_t muted() { return lv_color_hex(0xA3AD97); }  // labels, details
inline lv_color_t track() { return lv_color_hex(0x34422D); }  // meter tracks
inline lv_color_t forest() { return lv_color_hex(0x93B26C); }  // battery; good
inline lv_color_t mustard() { return lv_color_hex(0xE6B24A); }  // solar; stale, low
inline lv_color_t apricot() { return lv_color_hex(0xF19B66); }  // heater, inside
inline lv_color_t glacier() { return lv_color_hex(0x8DBBCB); }  // fridge
inline lv_color_t dusk() { return lv_color_hex(0xA99BD1); }  // Starlink
inline lv_color_t teal() { return lv_color_hex(0x62B8A5); }  // roof fan
inline lv_color_t teak() { return lv_color_hex(0xC99555); }  // propane
inline lv_color_t rust() { return lv_color_hex(0xE0735A); }  // faults, warnings

namespace size {
constexpr int cardRadius = 20;  // card corners
constexpr int accentEdge = 5;  // a card's painted edge
constexpr int cardGap = 10;  // between cards
constexpr int screenMargin = 12;  // hub screen edges
constexpr int cardPadding = 16;  // inside a card
constexpr int meterHeight = 8;  // capsule meters
constexpr int touchTarget = 64;  // smallest control
}  // namespace size

}  // namespace hub::theme

LV_FONT_DECLARE(font_hero);
LV_FONT_DECLARE(font_heroSmall);
LV_FONT_DECLARE(font_value);
LV_FONT_DECLARE(font_word);
LV_FONT_DECLARE(font_heading);
LV_FONT_DECLARE(font_body);
LV_FONT_DECLARE(font_detail);
LV_FONT_DECLARE(font_title);
LV_FONT_DECLARE(font_icon);
LV_FONT_DECLARE(font_iconLarge);

namespace hub::theme::font {
inline const lv_font_t* hero() { return &font_hero; }  // 88 px, 900: the biggest numbers (battery, inside, set temperature) (hero)
inline const lv_font_t* heroSmall() { return &font_heroSmall; }  // 72 px, 900: a big number with two lines under it (inside, with the air) (digits)
inline const lv_font_t* value() { return &font_value; }  // 40 px, 900: a card's number (digits)
inline const lv_font_t* word() { return &font_word; }  // 34 px, 900: a card's word (Standby, Online), big buttons (text)
inline const lv_font_t* heading() { return &font_heading; }  // 24 px, 900: the clock, page titles, switches (text)
inline const lv_font_t* body() { return &font_body; }  // 18 px, 800: secondary readings (text)
inline const lv_font_t* detail() { return &font_detail; }  // 15 px, 700: a card's detail line (text)
inline const lv_font_t* title() { return &font_title; }  // 13 px, 800: card titles (capitals), ages (text)
inline const lv_font_t* icon() { return &font_icon; }  // 18 px: card titles, status bar
inline const lv_font_t* iconLarge() { return &font_iconLarge; }  // 36 px: buttons
}  // namespace hub::theme::font

/// Icons: UTF-8 text in an icon font.
namespace hub::theme::icon {
constexpr const char battery[] = "\xEE\x81\x94";  // Lucide battery-charging
constexpr const char solar[] = "\xEE\x85\xB8";  // Lucide sun
constexpr const char heater[] = "\xEE\x83\x92";  // Lucide flame
constexpr const char inside[] = "\xEE\x86\x86";  // Lucide thermometer
constexpr const char fridge[] = "\xEE\x8D\xBB";  // Lucide refrigerator
constexpr const char propane[] = "\xEE\x94\xA5";  // Lucide cylinder
constexpr const char starlink[] = "\xEE\x91\x88";  // Lucide satellite-dish
constexpr const char air[] = "\xEE\x86\xB0";  // Lucide wind
constexpr const char fan[] = "\xEE\x8D\xB9";  // Lucide fan
constexpr const char online[] = "\xEE\x99\xAE";  // Lucide cloud-check
constexpr const char offline[] = "\xEE\x82\x8D";  // Lucide cloud-off
constexpr const char forward[] = "\xEE\x81\xAF";  // Lucide chevron-right
constexpr const char back[] = "\xEE\x81\xAE";  // Lucide chevron-left
constexpr const char power[] = "\xEE\x85\x80";  // Lucide power
constexpr const char minus[] = "\xEE\x84\x9C";  // Lucide minus
constexpr const char plus[] = "\xEE\x84\xBD";  // Lucide plus
constexpr const char warning[] = "\xEE\x86\x93";  // Lucide triangle-alert
constexpr const char notifications[] = "\xEE\x81\x99";  // Lucide bell
}  // namespace hub::theme::icon
