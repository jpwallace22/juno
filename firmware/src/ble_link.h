#pragma once
#include <string>

#include "uplink.h"

/// The hub's Bluetooth service for Juno in the van (docs/HUB-FIRST.md §3): `rx` (app → hub, write),
/// `tx` (hub → app, notify), `glance` (read, no session). Up to 2 app clients. Messages are the same
/// JSON as the server link, framed into chunks (lib/core/framing); each client's rules live in
/// lib/core/link_session. Waveshare build only.
namespace hub::ble {

/// After NimBLEDevice::init(). Commands run through `onCommand`, the same handler as the server's.
void begin(uplink::CommandHandler onCommand);
void poll();               // call from loop(): handles messages, sends snapshots every 5 s
int clients();             // app clients connected
bool watching();           // a signed-in client wants live snapshots
std::string describe();    // console "clients"

}  // namespace hub::ble
