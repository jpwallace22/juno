#include "internet.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <freertos/idf_additions.h>

#include <atomic>

#include "dish.h"
#include "log.h"
#include "net.h"
#include "ota.h"
#include "uplink.h"

namespace hub::internet {

namespace {
constexpr uint32_t kStack = 16 * 1024;  // in PSRAM: internal RAM is the scarce one

TaskHandle_t taskHandle = nullptr;
std::atomic<bool> idling{true}, stopped{false};

void task(void*) {
    esp_task_wdt_add(nullptr);  // as the main loop: stuck for a minute, the hub restarts
    while (true) {
        ota::feed();
        // Before asking about the Wi-Fi: the main loop takes that away and then looks at `idling`, so one of the two
        // always sees the other.
        idling = false;
        const bool wifi = net::connected() && !stopped;
        uplink::run(wifi);
        ota::feed();
        if (!stopped) dish::run();
        if (!wifi) idling = true;
        delay(20);
    }
}
}  // namespace

void begin() {
    // Behind everything else (priority 0), as data_usage: the encryption is work, and a press or the screen comes first.
    if (xTaskCreatePinnedToCoreWithCaps(task, "internet", kStack, nullptr, 0, &taskHandle, 1,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        taskHandle = nullptr;
        log::error("server and dish: their task couldn't start");
    }
}

bool idle() { return idling; }

void stop() { stopped = true; }

unsigned stackFree() { return taskHandle ? unsigned(uxTaskGetStackHighWaterMark(taskHandle)) : 0; }

}  // namespace hub::internet
