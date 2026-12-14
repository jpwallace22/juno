#ifdef HUB_BOARD_WAVESHARE
// The screen's display layer: the RGB panel, LVGL, and the screen task. What's on the screen is the
// dashboard view model (lib/core/dashboard) applied by the page (dashboard_page). Nothing outside the
// screen task touches LVGL.
#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <lvgl.h>

#include <algorithm>
#include <ctime>
#include <mutex>

#include "clock.h"
#include "console.h"
#include "dashboard.h"
#include "dashboard_page.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "expander.h"
#include "commands.h"
#include "heater_page.h"
#include "history.h"
#include "i2c.h"
#include "touch.h"
#include "net.h"
#include "screen.h"
#include "state.h"
#include "settings.h"
#include "uplink.h"
#include "uptime.h"

namespace hub::screen {

namespace {
constexpr int kW = 800, kH = 480;
constexpr Millis kRefreshEvery = kSecond;
// LVGL draws each changed area off-screen into this many lines of PSRAM, then the finished pixels
// are copied into the frame buffer. Drawing straight into the frame buffer showed tiles half-drawn
// (a flash on every update). An internal-RAM draw buffer copied faster but drew a full screen no
// faster (~235 ms either way, limited by text), so it isn't worth the internal RAM.
constexpr size_t kDrawLines = 60;

uint16_t* frame = nullptr;  // the panel's frame buffer (PSRAM)
esp_lcd_panel_handle_t panelHandle = nullptr;
TaskHandle_t taskHandle = nullptr;

// Pages: the dashboard, and the heater page opened from its tile.
lv_obj_t *dashScreen = nullptr, *heaterScreen = nullptr;
bool onHeater = false;

void showDashboard() {
    if (!onHeater) return;
    onHeater = false;
    heaterpage::reset();
    lv_screen_load(dashScreen);
}

void showHeater() {
    onHeater = true;
    lv_screen_load(heaterScreen);
}

// ---- Sleep: the backlight goes off after a while without a touch, and the screen stops counting as
// someone watching (docs/HUB-FIRST.md §2). A touch on a dark screen only wakes it.
constexpr Millis kSleepAfter = 2 * kMinute;  // a default; becomes a setting with the others
volatile bool awake = true;
volatile Millis lastTouch = 0;
bool swallowing = false;  // the touch that woke the screen: not passed on until the finger lifts
volatile bool logTouches = false;
volatile bool sleepRequested = false;  // from another task: the screen task does it

void wake() {
    if (awake) return;
    awake = true;
    expander::backlight(true);
    console.printf("screen: awake\n");
}

void sleep(bool asked) {
    awake = false;
    showDashboard();  // wake to the van at a glance
    expander::backlight(false);
    if (asked) console.printf("screen: asleep\n");
    else console.printf("screen: asleep (no touch for %lu min)\n", (unsigned long)(kSleepAfter / kMinute));
}

/// LVGL's touch input, read every LVGL cycle (~20 ms) on the screen task.
void readTouch(lv_indev_t*, lv_indev_data_t* data) {
    static bool wasDown = false;
    int x = 0, y = 0;
    const bool down = touch::read(x, y);
    if (down) {
        lastTouch = nowMs();
        if (!awake) {
            wake();
            swallowing = true;
        }
        if (!wasDown && logTouches) console.printf("touch: %d, %d%s\n", x, y, swallowing ? " (wake)" : "");
    } else {
        swallowing = false;
    }
    wasDown = down;
    data->point.x = x;
    data->point.y = y;
    data->state = down && !swallowing ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// Measurements (console "screen").
struct Stats {
    uint32_t renders = 0;   // lv_timer_handler calls that drew something
    uint64_t renderUs = 0;  // total time in those calls (draw + copy)
    uint32_t renderMaxUs = 0;
    uint64_t pixels = 0;    // copied into the frame buffer
    uint64_t copyUs = 0;
    uint64_t refreshUs = 0;  // building and applying the view model
    Millis since = 0;
} stats;
volatile bool flushed = false;
volatile uint32_t stressUntil = 0;  // millis(): redraw the whole screen every 100 ms until then

// ---- Panel: RGB, 16 MHz, frame buffer in PSRAM streamed through two SRAM bounce buffers (10 lines
// each, so the panel never waits on PSRAM). Pins and timings from the ESP32_Display_Panel board
// config for this board.

uint16_t* startPanel() {
    expander::begin();  // LCD in reset, backlight off
    expander::releaseLcdReset();
    delay(100);

    esp_lcd_rgb_panel_config_t cfg = {};
    cfg.clk_src = LCD_CLK_SRC_DEFAULT;
    cfg.timings.pclk_hz = 16 * 1000 * 1000;
    cfg.timings.h_res = kW;
    cfg.timings.v_res = kH;
    cfg.timings.hsync_pulse_width = 4;
    cfg.timings.hsync_back_porch = 8;
    cfg.timings.hsync_front_porch = 8;
    cfg.timings.vsync_pulse_width = 4;
    cfg.timings.vsync_back_porch = 8;
    cfg.timings.vsync_front_porch = 8;
    cfg.timings.flags.pclk_active_neg = 1;
    cfg.data_width = 16;
    cfg.bits_per_pixel = 16;
    cfg.num_fbs = 1;
    cfg.bounce_buffer_size_px = kW * 10;
    cfg.dma_burst_size = 64;
    cfg.hsync_gpio_num = 46;
    cfg.vsync_gpio_num = 3;
    cfg.de_gpio_num = 5;
    cfg.pclk_gpio_num = 7;
    cfg.disp_gpio_num = -1;
    const int data[16] = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40};  // B0-4, G0-5, R0-4
    for (int i = 0; i < 16; i++) cfg.data_gpio_nums[i] = data[i];
    cfg.flags.fb_in_psram = 1;

    esp_lcd_panel_handle_t& panel = panelHandle;
    if (esp_err_t err = esp_lcd_new_rgb_panel(&cfg, &panel); err != ESP_OK) {
        console.printf("screen: panel driver failed (%s)\n", esp_err_to_name(err));
        return nullptr;
    }
    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    void* fb = nullptr;
    esp_lcd_rgb_panel_get_frame_buffer(panel, 1, &fb);
    return static_cast<uint16_t*>(fb);
}

void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const int64_t t0 = esp_timer_get_time();
    const int w = a->x2 - a->x1 + 1;
    const auto* src = reinterpret_cast<const uint16_t*>(px);
    for (int y = a->y1; y <= a->y2; y++, src += w) memcpy(frame + y * kW + a->x1, src, w * 2);
    stats.copyUs += esp_timer_get_time() - t0;
    stats.pixels += uint64_t(w) * (a->y2 - a->y1 + 1);
    flushed = true;
    lv_display_flush_ready(d);
}

// ---- Content

ui::Status statusBar() {
    ui::Status s;
    if (clock::synced()) {
        time_t t = time(nullptr);
        struct tm lt;
        localtime_r(&t, &lt);
        char buf[24];
        strftime(buf, sizeof buf, "%l:%M %p", &lt);
        s.clock = buf[0] == ' ' ? buf + 1 : buf;
        strftime(buf, sizeof buf, "%a %b %e", &lt);  // "Mon Dec 14"
        s.date = buf;
        if (const size_t at = s.date.find("  "); at != std::string::npos) s.date.erase(at, 1);
    }
    using L = ui::Status::Link;
#ifdef HUB_BENCH
    s.link = L::bench;
#else
    // One state: on Wi-Fi the hub should be on the server, so the two aren't shown separately.
    s.link = uplink::connected() ? L::online : net::connected() ? L::connecting : L::offline;
#endif
    return s;
}

void refresh() {
    // Before the state: a command that has finished by now has its read-back in the state below.
    const commands::Status cmds = commands::status();
    VanState v;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        v = state;
    }
    const Day day = history::day();
    if (onHeater) heaterpage::apply(makeHeaterPage(v, nowMs(), watching(), day), statusBar(), cmds, nowMs());
    else page::apply(makeDashboard(v, nowMs(), settings::tank(), watching(), day), statusBar());
}

// ---- The screen task: the only code that touches LVGL.

void task(void*) {
    esp_task_wdt_add(nullptr);  // a hung screen restarts the hub, like a hung main loop
    Millis last = 0, lastStress = 0;
    stats.since = nowMs();
    lastTouch = nowMs();
    while (true) {
        esp_task_wdt_reset();
        const Millis now = nowMs();
        if (awake && (sleepRequested || now - lastTouch >= kSleepAfter)) sleep(sleepRequested);
        sleepRequested = false;
        if (!last || now - last >= kRefreshEvery) {
            last = now;
            const int64_t t0 = esp_timer_get_time();
            refresh();
            stats.refreshUs += esp_timer_get_time() - t0;
        }
        if (stressUntil && millis() < stressUntil) {
            if (now - lastStress >= 100) {
                lastStress = now;
                lv_obj_invalidate(lv_screen_active());
            }
        } else {
            stressUntil = 0;
        }
        flushed = false;
        const int64_t t0 = esp_timer_get_time();
        lv_timer_handler();
        if (flushed) {
            const uint32_t us = uint32_t(esp_timer_get_time() - t0);
            stats.renders++;
            stats.renderUs += us;
            stats.renderMaxUs = std::max(stats.renderMaxUs, us);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
}  // namespace

bool begin() {
    frame = startPanel();
    if (!frame) return false;
    void* draw = heap_caps_malloc(kW * kDrawLines * 2, MALLOC_CAP_SPIRAM);
    if (!draw) return void(console.printf("screen: no RAM for the draw buffer\n")), false;

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return millis(); });
    lv_display_t* disp = lv_display_create(kW, kH);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, draw, nullptr, kW * kDrawLines * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    if (touch::begin()) {
        lv_indev_t* in = lv_indev_create();
        lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(in, readTouch);
    }

    dashScreen = lv_screen_active();
    heaterScreen = lv_obj_create(nullptr);
    page::build(dashScreen, [] { showHeater(); });
    heaterpage::build(heaterScreen, [] { showDashboard(); });
    refresh();
    lv_timer_handler();
    expander::backlight(true);  // once there's something to see

    xTaskCreatePinnedToCore(task, "screen", 8 * 1024, nullptr, 1, &taskHandle, 1);
    // On restart, stop the panel first: with its DMA still streaming from PSRAM, a software restart
    // stalled and the chip's 1 s safety watchdog reset it instead (reason "watchdog", every update).
    esp_register_shutdown_handler([] { stop(); });  // a backstop; updates stop it earlier
    console.printf("screen: on\n");
    return true;
}

std::string describe() {
    const double secs = std::max<double>(1, (nowMs() - stats.since) / 1000.0);
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    char buf[300];
    snprintf(buf, sizeof buf,
             "%.0f s: %lu draws (%.1f/s), avg %.1f ms, max %.1f ms; copied %.1f KB/s (%.1f ms/s); content %.2f ms/s; "
             "stack free %u B; LVGL pool %u%% used; %s",
             secs, (unsigned long)stats.renders, stats.renders / secs,
             stats.renders ? stats.renderUs / 1000.0 / stats.renders : 0, stats.renderMaxUs / 1000.0,
             stats.pixels * 2 / 1024.0 / secs, stats.copyUs / 1000.0 / secs, stats.refreshUs / 1000.0 / secs,
             taskHandle ? unsigned(uxTaskGetStackHighWaterMark(taskHandle)) : 0u, unsigned(m.used_pct),
             awake ? "awake" : "asleep");
    return buf;
}

/// Stops the panel for good (until the next boot). Updates call it before writing flash: while flash is
/// written the panel's DMA interrupt can't run (CONFIG_LCD_RGB_ISR_IRAM_SAFE is off in the prebuilt
/// SDK), and a panel left stuck that way sometimes hung the restart until the chip's safety watchdog
/// reset it (2 in 6 updates logged "watchdog"). Safe to call twice.
void stop() {
    if (!panelHandle) return;
    {
        // Holding the bus: the screen task can't be paused mid-transfer with the lock (it reads touch).
        auto l = i2c::lock();
        if (taskHandle) {
            esp_task_wdt_delete(taskHandle);  // a paused task can't feed the watchdog: unregister it first
            vTaskSuspend(taskHandle);
        }
    }
    expander::backlight(false);
    esp_lcd_panel_del(panelHandle);
    panelHandle = nullptr;
}

bool isAwake() { return awake; }
void sleepNow() { sleepRequested = true; }
void setTouchLog(bool on) { logTouches = on; }

void resetStats() { stats = Stats{}, stats.since = nowMs(); }
void stress(uint32_t seconds) { resetStats(), stressUntil = millis() + seconds * 1000; }

}  // namespace hub::screen
#endif
