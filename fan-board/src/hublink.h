#pragma once
#include "fanlink.h"

/// The board's Bluetooth side (messages: fanlink.h, who may press: session.h): broadcasts its report, and
/// takes presses from the hub on a connection.
namespace hublink {

/// `first`: measured already, so the first broadcast is a real one.
void begin(const fanlink::Report& first);
/// Call often. `r`: what's measured now; told at once when a press finishes, or the Auto light or Wi-Fi
/// changes, and every second besides.
void poll(const fanlink::Report& r);
/// Something for the hub's log (`task logs`), now or when it's next connected. Also on the serial console. From the main
/// loop only.
void note(fanlink::Note::What what, int32_t value = 0);
/// An update has been asked for since the last call.
bool updateAsked();
bool hubConnected();
const char* status();

}  // namespace hublink
