#pragma once
#include <functional>

/// Firmware updates over the van Wi-Fi (ArduinoOTA, password-protected), plus the watchdog and the
/// "is this new firmware good?" check that lets the bootloader roll back a bad update.
///   pio run -e hub-ota -t upload      (the Mac on the van Wi-Fi; see ota.ini)
namespace hub::ota {

/// Watchdog: restarts the hub if loop() stops for 60 s. Call once in setup().
void beginWatchdog();
void feed();  // call every loop()

/// What to do around an update (pause and resume BLE scanning). Call once in setup().
void setHooks(std::function<void()> onUpdateStart, std::function<void()> onUpdateEnd);
/// Called by net when Wi-Fi comes up / goes away.
void startNetwork();
void stopNetwork();
void poll();  // call from loop(): handles updates and the rollback check

/// Whether this boot is a new firmware still waiting to prove itself.
bool pendingVerify();

}  // namespace hub::ota
