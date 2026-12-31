// The screen's display layer: the RGB panel, LVGL, and the screen task. What's on the screen is the
// dashboard view model (lib/core/dashboard) applied by the page (dashboard_page). Nothing outside the
// screen task touches LVGL.
#include <Arduino.h>
#include <freertos/idf_additions.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <lvgl.h>

#include <algorithm>
#include <ctime>
#include <mutex>

#include "log.h"
#include "clock.h"
#include "console.h"
#include "dashboard.h"
#include "dashboard_page.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "expander.h"
#include "fan_page_view.h"
#include "heater_page.h"
#include "level_page.h"
#include "leveling.h"
#include "notifications_page.h"
#include "history.h"
#include "i2c.h"
#include "touch.h"
#include "messages.h"
#include "net.h"
#include "problem_watch.h"
#include "screen.h"
#include "state.h"
#include "sensors.h"
#include "settings.h"
#include "settings_page.h"
#include "space_beam_page.h"
#include "space_beam_view.h"
#include "leveling_session.h"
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

esp_lcd_panel_handle_t panelHandle = nullptr;
TaskHandle_t taskHandle = nullptr;

// ---- Pages and the page cache (docs/HUB.md, "The screen").
// The panel keeps three frame buffers (its maximum), each holding a page's last picture. The dashboard
// always has slot 0; other pages share slots 1 and 2, least recently used first. Opening a page whose
// picture is cached shows it at once and redraws it in place with current data (unchanged pixels stay
// unchanged, so only changed numbers visibly update). Opening one that isn't is drawn off-screen into a
// free slot and shown when finished: never a top-to-bottom wipe. A new page: an entry in Page, a screen
// in pageScreens, and its apply in refresh().
enum Page { kDashboard, kHeater, kNotifications, kLevel, kFan, kSettings, kSpaceBeam, kPages };
constexpr int kSlots = 3;
lv_obj_t* pageScreens[kPages] = {};
int8_t slotOfPage[kPages] = {0, -1, -1, -1, -1, -1, -1};  // the slot holding the page's picture, or -1
int8_t pageInSlot[kSlots] = {kDashboard, -1, -1};
Millis slotUsedAt[kSlots] = {};
constexpr uint32_t kStack = 16 * 1024;  // in PSRAM: internal RAM is the scarce one. So it must not write flash.
uint16_t* slotFrame[kSlots] = {};       // the panel's frame buffers (PSRAM)
Page current = kDashboard;
int visibleSlot = 0;
uint16_t* target = nullptr;     // where LVGL's drawing goes (flush)
volatile int pendingFlip = -1;  // a slot to show once LVGL finishes drawing into it
int64_t switchStartUs = 0;      // when the page switch began (console log)
const char* const kPageNames[kPages] = {"dashboard", "heater", "notifications", "level", "fan", "settings", "beam"};

void refresh();

/// Shows a slot's frame buffer: the panel switches to it (no copy) from the next frame.
void showSlot(int slot) {
    esp_lcd_panel_draw_bitmap(panelHandle, 0, 0, kW, kH, slotFrame[slot]);
    visibleSlot = slot;
}

void showPage(Page p) {
    if (p == current) return;
    ui::GraphTouch::clear();
    if (current == kHeater) heaterpage::reset();
    if (current == kFan) fanpage::reset();
    if (current == kSettings) settingspage::reset();
    current = p;
    int slot = slotOfPage[p];
    const bool cached = slot >= 0 && pageInSlot[slot] == p;
    if (!cached) {
        // The least recently used of slots 1 and 2 that isn't on screen (the dashboard keeps slot 0).
        slot = slotUsedAt[1] <= slotUsedAt[2] ? 1 : 2;
        if (slot == visibleSlot) slot = 3 - slot;
        if (pageInSlot[slot] >= 0) slotOfPage[pageInSlot[slot]] = -1;
        pageInSlot[slot] = int8_t(p), slotOfPage[p] = int8_t(slot);
    }
    slotUsedAt[slot] = nowMs();
    target = slotFrame[slot];
    refresh();  // current data before anything shows
    lv_screen_load(pageScreens[p]);
    switchStartUs = esp_timer_get_time();
    if (cached) {
        showSlot(slot);
        console.printf("screen: %s page (cached), shown at once\n", kPageNames[p]);
    } else {
        pendingFlip = slot;
    }
}

// The phone's leveling (leveling_session.h). wantLeveling, from the main loop: 1 started, 0 over, -1 nothing new.
volatile int wantLeveling = -1;
LevelingScreen levelingScreen;

// Taps ask; the screen task switches between LVGL cycles (an event callback runs deep in LVGL's stack).
volatile int wantPage = -1;
void showDashboard() { wantPage = kDashboard; }
void showHeater() { wantPage = kHeater; }
void showNotifications() { wantPage = kNotifications; }
void showLevel() { wantPage = kLevel; }
void showFan() { wantPage = kFan; }
void showSettings() { wantPage = kSettings; }
void showSpaceBeam() { wantPage = kSpaceBeam; }

// ---- Sleep: the backlight goes off after a while without a touch, and the screen stops counting as
// someone watching (docs/HUB.md, "Watching and idle"). A touch on a dark screen only wakes it.
volatile int sleepMin = 2;  // the setting, as last read (refresh): 0, never
volatile bool awake = true;
volatile Millis lastTouch = 0;
bool swallowing = false;  // the touch that woke the screen: not passed on until the finger lifts
volatile bool logTouches = false;
volatile int fingerX = 0, fingerY = 0;  // console "touch hold": a finger there until fingerUntil
volatile Millis fingerUntil = 0;
volatile bool sleepRequested = false;  // from another task: the screen task does it

void wake() {
    if (awake) return;
    awake = true;
    expander::backlight(true);
    console.printf("screen: awake\n");
}

void sleep(bool asked) {
    awake = false;
    levelingScreen.moved();
    showPage(kDashboard);  // wake to the van at a glance
    expander::backlight(false);
    if (asked) console.printf("screen: asleep\n");
    else console.printf("screen: asleep (no touch for %lu min)\n", (unsigned long)sleepMin);
}

/// LVGL's touch input, read every LVGL cycle (~20 ms) on the screen task.
void readTouch(lv_indev_t*, lv_indev_data_t* data) {
    static bool wasDown = false;
    int x = 0, y = 0;
    bool down = touch::read(x, y);
    if (!down && nowMs() < fingerUntil) x = fingerX, y = fingerY, down = true;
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
    // Not while a page is being drawn off-screen: a tap would land on a page you can't see yet.
    data->state = down && !swallowing && pendingFlip < 0 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// Measurements (console "screen").
struct Stats {
    uint32_t renders = 0;   // lv_timer_handler calls that drew something
    uint64_t renderUs = 0;  // total time in those calls (draw + copy)
    uint32_t renderMaxUs = 0;
    uint64_t pixels = 0;  // copied into the frame buffer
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
    cfg.num_fbs = kSlots;  // the page cache (showPage)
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
        log::error("screen: panel driver failed (%s)", esp_err_to_name(err));
        return nullptr;
    }
    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    void* fb[kSlots] = {};
    esp_lcd_rgb_panel_get_frame_buffer(panel, kSlots, &fb[0], &fb[1], &fb[2]);
    for (int i = 0; i < kSlots; i++) slotFrame[i] = static_cast<uint16_t*>(fb[i]);
    return slotFrame[0];
}

void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const int64_t t0 = esp_timer_get_time();
    const int w = a->x2 - a->x1 + 1;
    const auto* src = reinterpret_cast<const uint16_t*>(px);
    for (int y = a->y1; y <= a->y2; y++, src += w) memcpy(target + y * kW + a->x1, src, w * 2);
    stats.copyUs += esp_timer_get_time() - t0;
    stats.pixels += uint64_t(w) * (a->y2 - a->y1 + 1);
    flushed = true;
    // A page drawn off-screen: shown once its last area is in.
    if (pendingFlip >= 0 && lv_display_flush_is_last(d)) {
        showSlot(pendingFlip);
        pendingFlip = -1;
        console.printf("screen: %s page (drawn off-screen), shown after %.0f ms\n", kPageNames[current],
                       (esp_timer_get_time() - switchStartUs) / 1000.0);
    }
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

settingspage::Now settingsNow() {
    settingspage::Now n;
    n.sleepMin = settings::screenSleepMin();
    n.notifyOff = 0;
    const auto off = settings::notifyOff();
    for (const auto& e : problems::entries()) n.notifyOff += off.count(e.key);
    n.levelSet = settings::level().has_value();
    n.upS = nowMs() / kSecond;
    n.wifi = net::signal();
    n.firmware = messages::kFirmware;
    return n;
}

void refresh() {
    VanState v;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        v = state;
    }
    const Day day = history::day();
    sleepMin = settings::screenSleepMin();
    if (current == kHeater) heaterpage::apply(makeHeaterPage(v, nowMs(), day), statusBar(), nowMs());
    else if (current == kNotifications) notifypage::apply(statusBar());
    else if (current == kLevel) levelpage::apply(sensors::levelPage(), statusBar());
    else if (current == kFan)
        fanpage::apply(v.fan, v.fanAt, day.fan, makeDashboard(v, nowMs(), {}, day).inside, statusBar(), nowMs());
    else if (current == kSpaceBeam)
        beampage::apply(makeSpaceBeamPage(v, nowMs(), clock::synced() ? time(nullptr) : 0), statusBar());
    else if (current == kSettings) settingspage::apply(settingsNow(), statusBar());
    else page::apply(makeDashboard(v, nowMs(), settings::tank(), day), statusBar());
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
        // The Level page stays on (you're watching it while you drive onto blocks); asked-for sleep still works.
        if (awake &&
            (sleepRequested || (current != kLevel && sleepMin && now - lastTouch >= Millis(sleepMin) * kMinute)))
            sleep(sleepRequested);
        if (const int p = wantPage; p >= 0) {
            wantPage = -1;
            levelingScreen.moved();
            showPage(Page(p));
            lastTouch = now;  // leaving the Level page starts the sleep timer afresh
        }
        sleepRequested = false;
        if (const int on = wantLeveling; on >= 0 && pendingFlip < 0) {  // not while another page is being drawn
            wantLeveling = -1;
            if (on) {
                levelingScreen.started(awake && current == kLevel);
                wake();
                showPage(kLevel);
            } else if (levelingScreen.over()) {
                showPage(kDashboard);
            }
            lastTouch = now;
        }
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
    target = startPanel();  // slot 0, the dashboard's, on screen first
    if (!target) return false;
    void* draw = heap_caps_malloc(kW * kDrawLines * 2, MALLOC_CAP_SPIRAM);
    if (!draw) return void(log::error("screen: no RAM for the draw buffer")), false;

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

    pageScreens[kDashboard] = lv_screen_active();
    pageScreens[kHeater] = lv_obj_create(nullptr);
    pageScreens[kNotifications] = lv_obj_create(nullptr);
    pageScreens[kLevel] = lv_obj_create(nullptr);
    pageScreens[kFan] = lv_obj_create(nullptr);
    pageScreens[kSettings] = lv_obj_create(nullptr);
    pageScreens[kSpaceBeam] = lv_obj_create(nullptr);
    page::build(pageScreens[kDashboard], {[] { showHeater(); }, [] { showFan(); }, [] { showSettings(); },
                                          [] { showLevel(); }, [] { showSpaceBeam(); }});
    beampage::build(pageScreens[kSpaceBeam], [] { showDashboard(); });
    fanpage::build(pageScreens[kFan], [] { showDashboard(); });
    levelpage::build(pageScreens[kLevel], [] { showDashboard(); });
    notifypage::build(pageScreens[kNotifications], [] { showSettings(); });
    settingspage::build(
        pageScreens[kSettings],
        {[] { showDashboard(); }, [] { showNotifications(); },
         [](int m) { settings::edit("{\"screenSleepMin\":" + std::to_string(m) + "}", "the hub screen"); },
         [] { return sensors::setLevel("the hub screen"); }});
    heaterpage::build(pageScreens[kHeater], [] { showDashboard(); });
    refresh();
    lv_timer_handler();
    expander::backlight(true);  // once there's something to see

    if (xTaskCreatePinnedToCoreWithCaps(task, "screen", kStack, nullptr, 1, &taskHandle, 1,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        taskHandle = nullptr;
        log::error("screen: its task couldn't start");
    }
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
void leveling(bool on) { wantLeveling = on; }
void sleepNow() { sleepRequested = true; }
void setTouchLog(bool on) { logTouches = on; }
void finger(int x, int y, uint32_t ms) { fingerX = x, fingerY = y, fingerUntil = nowMs() + ms; }

void resetStats() { stats = Stats{}, stats.since = nowMs(); }
bool page(const std::string& name) {
    for (int p = 0; p < kPages; p++)
        if (name == kPageNames[p]) return wantPage = p, true;
    return false;
}

void stress(uint32_t seconds) { resetStats(), stressUntil = millis() + seconds * 1000; }

}  // namespace hub::screen
