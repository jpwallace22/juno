#include "log.h"
#include "ota.h"

#include <ArduinoOTA.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>

#include <atomic>

#include "console.h"
#include "net.h"
#include "config.h"
#include "uplink.h"
#include "uptime.h"

// Arduino marks every new firmware "good" at boot unless this returns true. We do it ourselves
// once the firmware has proven itself, so a bad update rolls back on its next restart.
extern "C" bool verifyRollbackLater() { return true; }

namespace hub::ota {

namespace {
constexpr uint32_t kWatchdogMs = 60'000;
// A new firmware is good only once it reaches the server. If it's on the van Wi-Fi but hasn't
// reached the server within this long, it's broken: roll back. (Updates only arrive over that
// Wi-Fi, so Starlink is on when one lands. If it goes off before the new build reaches the server,
// the build keeps running unconfirmed, and the next restart returns to the last confirmed one.)
// HUB_PROVE_WITHIN_MIN only exists for the rollback test build.
#ifndef HUB_PROVE_WITHIN_MIN
#define HUB_PROVE_WITHIN_MIN 10
#endif
constexpr Millis kProveWithin = HUB_PROVE_WITHIN_MIN * kMinute;

bool networkUp = false;
std::atomic<bool> pending{false}, decided{false};  // the internet task reads them, for the health record
Millis wifiSeenAt = 0;
std::function<void()> updateStart, updateEnd;

void markGood(const char* why) {
    esp_ota_mark_app_valid_cancel_rollback();
    decided = true;
    log::info("firmware: marked good (%s)", why);
}
}  // namespace

void beginWatchdog() {
    esp_task_wdt_config_t cfg = {};
    cfg.timeout_ms = kWatchdogMs;
    cfg.idle_core_mask = 0;  // watch our loop, not the idle tasks
    cfg.trigger_panic = true;
    if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
    esp_task_wdt_add(nullptr);  // this (the loop) task

    esp_ota_img_states_t state;
    const esp_partition_t* running = esp_ota_get_running_partition();
    pending = esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
    decided = !pending;
    if (pending) console.printf("firmware: new, will confirm once it reaches the server\n");
#ifdef HUB_TEST_BAD_SERVER
    console.printf("firmware: ROLLBACK TEST BUILD (points at a server that doesn't exist)\n");
#endif
}

void feed() { esp_task_wdt_reset(); }

void setHooks(std::function<void()> onUpdateStart, std::function<void()> onUpdateEnd) {
    updateStart = std::move(onUpdateStart);
    updateEnd = std::move(onUpdateEnd);
}

void startNetwork() {
    if (networkUp) return;
    ArduinoOTA.setHostname(HUB_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.setMdnsEnabled(false);  // net already runs mDNS as junohub.local
    ArduinoOTA.onStart([] {
        log::info("firmware: update starting");
        if (updateStart) updateStart();
    });
    ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
        feed();  // an upload takes longer than the watchdog allows otherwise
        static unsigned lastPct = 0;
        unsigned pct = total ? done * 100 / total : 0;
        if (pct >= lastPct + 10 || pct == 100) console.printf("firmware: %u %%\n", lastPct = pct);
    });
    ArduinoOTA.onEnd([] { log::info("firmware: update written, restarting"); });
    ArduinoOTA.onError([](ota_error_t e) {
        log::error("firmware: update failed (%d)", int(e));
        if (updateEnd) updateEnd();
    });
    ArduinoOTA.begin();
    networkUp = true;
    if (!wifiSeenAt) wifiSeenAt = nowMs();
}

void stopNetwork() {
    if (!networkUp) return;
    ArduinoOTA.end();
    networkUp = false;
}

void poll() {
    if (networkUp) ArduinoOTA.handle();
    if (decided) return;
    if (uplink::connected()) return markGood("reached the server");
    if (!wifiSeenAt || nowMs() - wifiSeenAt < kProveWithin) return;
    // On Wi-Fi for 10 min but never reached the server: this firmware is broken. Restart onto the
    // previous one.
    log::error("firmware: never reached the server, rolling back");
    delay(200);
    esp_ota_mark_app_invalid_rollback_and_reboot();
}

bool pendingVerify() { return pending && !decided; }

}  // namespace hub::ota
