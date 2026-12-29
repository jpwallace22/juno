#pragma once

/// Everything that waits for the internet or the dish, on a task of its own: up to 13 s to reach the server and 12 s for
/// a slow dish, which no press should wait for (docs/HUB.md, "How the code is laid out"). It owns the server's socket
/// and the dish's readings. Its stack is in PSRAM, so it must not write flash: uplink::poll does that, on the main loop.
namespace hub::internet {

void begin();  // after uplink::begin
/// It holds nothing that needs the Wi-Fi, so the radio can go off. Take net::connected() away first.
bool idle();
/// A firmware update is starting: it closes the server's socket and starts nothing new, until the restart. Never waits.
void stop();
unsigned stackFree();  // the least its stack has had left, in bytes

}  // namespace hub::internet
