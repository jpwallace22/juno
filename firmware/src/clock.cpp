#include "clock.h"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_sntp.h>
#include <sys/time.h>

#include <cstdlib>
#include <ctime>
#include <string>

#include "kept.h"
#include "log.h"
#include "uptime.h"

namespace hub::clock {

namespace {
// The van moves; until settings give a timezone, use Pacific (handles DST).
constexpr const char* kDefaultTimezone = "PST8PDT,M3.2.0,M11.1.0";
std::string timezone = kDefaultTimezone;
bool started = false;

constexpr uint32_t kClockMagic = 0x434C4B31;  // "CLK1"
RTC_NOINIT_ATTR KeptClock kept;               // the chip's restart-proof memory: survives a restart, not a power cut
Millis lastKept = 0;
int64_t restoredTo = 0;  // the time restored at boot (0: none), and when
Millis restoredAtMs = 0;
volatile bool internetSet = false;

void onInternetTime(timeval* tv) {  // the SNTP task, on every sync
    if (!internetSet && restoredTo) {
        // Where the restored clock would be now, against the internet's time.
        const int64_t expected = restoredTo + int64_t((nowMs() - restoredAtMs) / kSecond);
        const int64_t off = int64_t(tv->tv_sec) - expected;
        log::info("clock: set from the internet; the restored time was %lld s %s", (long long)(off < 0 ? -off : off),
                  off < 0 ? "fast" : "slow");
    }
    internetSet = true;
}
}  // namespace

int64_t lastBootS() { return valid(kept, kClockMagic) ? int64_t(kept.uptimeS) : -1; }

void restore() {
    if (const int64_t t = restoredEpoch(kept, kClockMagic, nowMs() / 1000.0)) {
        timeval tv{time_t(t), 0};
        settimeofday(&tv, nullptr);
        restoredTo = t, restoredAtMs = nowMs();
    }
}

bool verified() { return internetSet; }

void keep() {
    const Millis now = nowMs();
    if (lastKept && now - lastKept < kSecond) return;
    lastKept = now;
    kept.epoch = synced() ? int64_t(time(nullptr)) : 0;
    kept.uptimeS = uint32_t(now / kSecond);
    seal(kept, kClockMagic);
}

void sync() {
    if (started) return;
    started = true;
    sntp_set_time_sync_notification_cb(onInternetTime);
    configTzTime(timezone.c_str(), "pool.ntp.org", "time.google.com");
}

void setTimezone(const std::string& posixTz) {
    timezone = posixTz.empty() ? kDefaultTimezone : posixTz;
    setenv("TZ", timezone.c_str(), 1);
    tzset();
}

bool synced() { return time(nullptr) > 1'700'000'000; }

uint32_t epochForUptime(int64_t uptimeS) {
    if (!synced()) return 0;
    const int64_t nowUp = int64_t(nowMs() / kSecond);
    return uint32_t(int64_t(time(nullptr)) - (nowUp - uptimeS));
}

void format(uint32_t epoch, char* out, size_t n) {
    if (!epoch) {
        // Not synced: show how long ago, from uptime.
        snprintf(out, n, "(no clock)");
        return;
    }
    time_t t = time_t(epoch);
    struct tm lt;
    localtime_r(&t, &lt);
    strftime(out, n, "%a %H:%M", &lt);
}

}  // namespace hub::clock
