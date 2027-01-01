#pragma once
// Generated from design/tokens.json by `task design` (docs/DESIGN.md). Edit that file, not this one.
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
inline lv_color_t peony() { return lv_color_hex(0xE592BE); }  // the van's locks and engine
inline lv_color_t rust() { return lv_color_hex(0xE0735A); }  // faults, warnings
inline lv_color_t batteryFill() { return lv_color_hex(0x36442C); }  // the battery card, up to its charge
inline lv_color_t solarFill() { return lv_color_hex(0x4C4A29); }  // today's sun, on the solar card
inline lv_color_t fridgeFill() { return lv_color_hex(0x3E514A); }  // the fridge's day, on its card
inline lv_color_t propaneFill() { return lv_color_hex(0x4C482D); }  // the propane card, up to what's left
inline lv_color_t lowFill() { return lv_color_hex(0x534F2B); }  // a card's fill when it's low
inline lv_color_t criticalFill() { return lv_color_hex(0x433B2A); }  // a card's fill when it's critical
inline lv_color_t horizon() { return lv_color_hex(0x644C33); }  // top of the inside's day, fading out
inline lv_color_t chosen() { return lv_color_hex(0x4A5A42); }  // the chosen mode or level, the big button's edge
inline lv_color_t apricotPressed() { return lv_color_hex(0xD1855A); }  // a solid heater card under the finger
inline lv_color_t tealPressed() { return lv_color_hex(0x55A090); }  // a solid fan card under the finger
inline lv_color_t duskPressed() { return lv_color_hex(0x9489B5); }  // a solid Space Beam card under the finger
inline lv_color_t apricotTrack() { return lv_color_hex(0xC68057); }  // the level bar's track on solid apricot
inline lv_color_t tealTrack() { return lv_color_hex(0x549A89); }  // the speed bar's track on solid teal
inline lv_color_t ground() { return lv_color_hex(0x3A4933); }  // the ground the van stands on (Level)
inline lv_color_t rubber() { return lv_color_hex(0x2B2C2F); }  // a tire with no blocks (Level)
inline lv_color_t outline() { return lv_color_hex(0x111214); }  // the van's outlines (Level)
inline lv_color_t tireEdge() { return lv_color_hex(0x5A6852); }  // a tire's edge on the dark card (Level)

namespace size {
constexpr int cardRadius = 20;  // card corners
constexpr int accentEdge = 5;  // a card's painted edge
constexpr int cardGap = 10;  // between cards
constexpr int screenMargin = 12;  // hub screen edges
constexpr int cardPadding = 16;  // inside a card
constexpr int meterHeight = 8;  // capsule meters
constexpr int touchTarget = 64;  // smallest control
constexpr int dot = 8;  // the age dot
constexpr int barWidth = 14;  // the speed or level bar
constexpr int stateEdge = 2;  // the heater's and fan's outline
}  // namespace size

}  // namespace hub::theme

LV_FONT_DECLARE(font_display);
LV_FONT_DECLARE(font_hero);
LV_FONT_DECLARE(font_heroSmall);
LV_FONT_DECLARE(font_value);
LV_FONT_DECLARE(font_word);
LV_FONT_DECLARE(font_heading);
LV_FONT_DECLARE(font_body);
LV_FONT_DECLARE(font_detail);
LV_FONT_DECLARE(font_title);
LV_FONT_DECLARE(font_age);
LV_FONT_DECLARE(font_icon);
LV_FONT_DECLARE(font_iconMedium);
LV_FONT_DECLARE(font_iconLarge);
LV_FONT_DECLARE(font_iconEndless);

namespace hub::theme::font {
inline const lv_font_t* display() { return &font_display; }  // 128 px, 900: inside, on the dashboard (digits)
inline const lv_font_t* hero() { return &font_hero; }  // 88 px, 900: inside on a page, the set temperature (digits)
inline const lv_font_t* heroSmall() { return &font_heroSmall; }  // 72 px, 900: the battery (digits)
inline const lv_font_t* value() { return &font_value; }  // 40 px, 900: a card's number, a page's state (text)
inline const lv_font_t* word() { return &font_word; }  // 34 px, 900: a card's word (Heating, Online), big buttons (text)
inline const lv_font_t* heading() { return &font_heading; }  // 24 px, 900: the clock, page titles, switches (text)
inline const lv_font_t* body() { return &font_body; }  // 18 px, 800: secondary readings (text)
inline const lv_font_t* detail() { return &font_detail; }  // 15 px, 700: a card's detail line (text)
inline const lv_font_t* title() { return &font_title; }  // 15 px, 800: card titles (sentence case), labels (text)
inline const lv_font_t* age() { return &font_age; }  // 13 px, 700: ages (text)
inline const lv_font_t* icon() { return &font_icon; }  // 18 px: card titles, status bar
inline const lv_font_t* iconMedium() { return &font_iconMedium; }  // 24 px: settings rows
inline const lv_font_t* iconLarge() { return &font_iconLarge; }  // 36 px: buttons
inline const lv_font_t* iconEndless() { return &font_iconEndless; }  // 32 px: a battery that doesn't run out
}  // namespace hub::theme::font

/// Icons: UTF-8 text in an icon font.
namespace hub::theme::icon {
constexpr const char down[] = "\xEE\x81\x82";  // Lucide arrow-down
constexpr const char settings[] = "\xEE\x85\x94";  // Lucide settings
constexpr const char sleep[] = "\xEE\x84\x9E";  // Lucide moon
constexpr const char hub[] = "\xEE\x82\xA9";  // Lucide cpu
constexpr const char check[] = "\xEE\x81\xAC";  // Lucide check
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
constexpr const char lock[] = "\xEE\x84\x8B";  // Lucide lock
constexpr const char unlock[] = "\xEE\x84\x8C";  // Lucide lock-open
constexpr const char done[] = "\xEE\x81\xAC";  // Lucide check
constexpr const char minus[] = "\xEE\x84\x9C";  // Lucide minus
constexpr const char plus[] = "\xEE\x84\xBD";  // Lucide plus
constexpr const char warning[] = "\xEE\x86\x93";  // Lucide triangle-alert
constexpr const char notifications[] = "\xEE\x81\x99";  // Lucide bell
constexpr const char endless[] = "\xEE\x87\xA7";  // Lucide infinity
}  // namespace hub::theme::icon
