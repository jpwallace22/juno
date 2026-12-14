#include "clock.h"

#include <Arduino.h>
#include <esp_sntp.h>

#include <cstdlib>
#include <ctime>
#include <string>

#include "uptime.h"

namespace hub::clock {

namespace {
// The van moves; until settings give a timezone, use Pacific (handles DST).
constexpr const char* kDefaultTimezone = "PST8PDT,M3.2.0,M11.1.0";
std::string timezone = kDefaultTimezone;
bool started = false;
}  // namespace

void sync() {
    if (started) return;
    started = true;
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
