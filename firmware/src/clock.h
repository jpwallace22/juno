#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

/// Wall-clock time. Synced by SNTP whenever the hub is on the van Wi-Fi; before the first sync,
/// times are shown as uptime. A reboot loses it until the next sync.
namespace hub::clock {

void sync();          // start SNTP (call when Wi-Fi comes up)
/// From settings, applied at boot; empty means the default (Pacific). Applied at once, so times are
/// local even before Wi-Fi syncs the clock (the chip keeps the time across a software restart).
void setTimezone(const std::string& posixTz);
bool synced();
/// Unix time for a given uptime in seconds, or 0 if never synced.
uint32_t epochForUptime(int64_t uptimeS);  // negative: before this boot
/// "Sat 14:05" in local time when synced, else "+3h 12m" (uptime).
void format(uint32_t epoch, char* out, size_t n);

}  // namespace hub::clock
