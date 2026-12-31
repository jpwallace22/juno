#include "insights.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <nvs.h>

#include <cstring>
#include <ctime>
#include <vector>

#include "clock.h"
#include "log.h"
#include "requests.h"
#include "state.h"

namespace hub::insights {

namespace {
constexpr const char* kSaved = "weather";
Preferences prefs;

Forecast* forecast = nullptr;  // in PSRAM: this small, it would go to internal RAM by itself
bool unsaved = false, noRoom = false;
int saveMs = -1;  // how long the last save took

bool keep(const Forecast& f) {
    if (!forecast) {
        void* p = heap_caps_malloc(sizeof(Forecast), MALLOC_CAP_SPIRAM);
        if (!p) return log::error("insights: no memory for the weather"), false;
        forecast = new (p) Forecast();
    }
    *forecast = f;
    return true;
}

size_t freeEntries() {
    nvs_stats_t s{};
    return nvs_get_stats(nullptr, &s) == ESP_OK ? s.available_entries : 0;
}

bool pressUnderWay() {
    if (requests::busy()) return true;
    std::lock_guard<std::mutex> lock(stateMu);
    return state.fan && state.fan->busy;
}
}  // namespace

void begin() {
    prefs.begin("insights", false);
    const size_t n = prefs.getBytesLength(kSaved);
    if (!n) return;
    std::vector<uint8_t> saved(n);
    prefs.getBytes(kSaved, saved.data(), n);
    if (const auto f = Forecast::load(saved.data(), n)) keep(*f);
    else log::warn("insights: the saved weather can't be read: waiting for the phone's");
}

void weather(const Forecast& f, const char* from) {
    if (!keep(f)) return;
    unsaved = true;
    log::info("insights: weather from %s, %u hours", from, unsigned(f.hours()));
}

uint32_t weatherGot() { return forecast ? forecast->got() : 0; }

void poll() {
    if (!unsaved) return;
    switch (saveForecast(pressUnderWay(), freeEntries())) {
        case SaveForecast::wait: return;
        case SaveForecast::noRoom:
            if (!noRoom) log::warn("insights: too little flash free to save the weather: a restart loses it");
            noRoom = true, unsaved = false;
            return;
        case SaveForecast::now: break;
    }
    const int64_t t = esp_timer_get_time();
    const bool ok = prefs.putBytes(kSaved, forecast, sizeof(Forecast)) == sizeof(Forecast);
    saveMs = int((esp_timer_get_time() - t) / 1000);
    unsaved = noRoom = false;
    if (ok) log::info("insights: weather saved in %d ms", saveMs);
    else log::error("insights: the weather couldn't be saved: a restart loses it");
}

std::string describe() {
    char buf[200];
    std::string out = "no weather yet";
    if (forecast && clock::synced()) {
        const int64_t now = time(nullptr);
        snprintf(buf, sizeof buf, "weather %.1f h old, %d of %u hours left", double(now - forecast->got()) / 3600,
                 forecast->hoursLeft(now), unsigned(forecast->hours()));
        out = buf;
    } else if (forecast) {
        out = "weather, but the hub doesn't know the time";
    }
    if (unsaved) out += ", not saved yet";
    if (noRoom) out += ", no room to save it";
    if (saveMs >= 0) out += ", saved in " + std::to_string(saveMs) + " ms";
    snprintf(buf, sizeof buf, "; settings' flash: %u bytes free", unsigned(freeEntries() * kFlashEntry));
    return out + buf;
}

}  // namespace hub::insights
