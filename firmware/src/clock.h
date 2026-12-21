#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

/// Wall-clock time. Synced by SNTP whenever the hub is on the van Wi-Fi; kept through a restart (not a
/// power cut) in the chip's restart-proof memory; before either, times are shown as uptime.
namespace hub::clock {

void sync();          // start SNTP (call when Wi-Fi comes up)
/// The last boot's length in seconds, from the clock kept each second in restart-proof memory; -1 if
/// nothing sound was kept (a power cut, a first boot). Reads only.
int64_t lastBootS();
/// After a restart the hub decided to restore from (keep.h): the clock carries on from the kept time, a
/// second or two from right, until the internet time confirms it (verified()).
void restore();
/// The internet time has set the clock this boot: what the server link waits for, so nothing is sent
/// with a restored time that hasn't been checked. If the clock was restored, logs how far off it was.
bool verified();
void keep();          // call from loop(): writes the kept clock once a second
/// From settings, applied at boot; empty means the default (Pacific). Applied at once, so times are
/// local even before Wi-Fi syncs the clock (the chip keeps the time across a software restart).
void setTimezone(const std::string& posixTz);
bool synced();
/// Unix time for a given uptime in seconds, or 0 if never synced.
uint32_t epochForUptime(int64_t uptimeS);  // negative: before this boot
/// "Sat 14:05" in local time when synced, else "+3h 12m" (uptime).
void format(uint32_t epoch, char* out, size_t n);

}  // namespace hub::clock
