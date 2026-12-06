#include "clock.h"

#include <Arduino.h>
#include <esp_sntp.h>

#include <ctime>

#include "uptime.h"

namespace hub::clock {

namespace {
// The van moves; until Juno sends a timezone, use Pacific (the Mac's zone at build time; handles DST).
constexpr const char* kTimezone = "PST8PDT,M3.2.0,M11.1.0";
bool started = false;
}  // namespace

void sync() {
    if (started) return;
    started = true;
    configTzTime(kTimezone, "pool.ntp.org", "time.google.com");
}

bool synced() { return time(nullptr) > 1'700'000'000; }

uint32_t epochForUptime(uint64_t uptimeS) {
    if (!synced()) return 0;
    const uint64_t nowUp = nowMs() / kSecond;
    return uint32_t(uint64_t(time(nullptr)) - (nowUp - uptimeS));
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
