// LVGL settings for the new hub's screen (Waveshare build). Anything not set here keeps LVGL's
// default (lv_conf_internal.h).
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565  // the panel's format

// LVGL's own allocator, on one pool in PSRAM: internal RAM stays free for Wi-Fi, TLS and Bluetooth.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (256 * 1024U)
#define LV_MEM_POOL_INCLUDE <esp_heap_caps.h>
#define LV_MEM_POOL_ALLOC(size) heap_caps_malloc(size, MALLOC_CAP_SPIRAM)
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_USE_OS LV_OS_NONE  // LVGL runs only in the screen task
#define LV_DEF_REFR_PERIOD 33
#define LV_USE_LOG 0

// Fonts: Nunito and Lucide, generated from design/tokens.json (src/fonts, theme.h); none of LVGL's own.
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(font_detail)
#define LV_FONT_DEFAULT &font_detail

#endif  // LV_CONF_H
