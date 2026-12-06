#pragma once
#include <string>

/// The van Wi-Fi (Starlink Mini). Off by default; checks for the network once a minute and joins
/// when it appears (docs/HUB.md §5.4). While joined: mDNS `junohub.local` and the TCP console.
namespace hub::net {

void begin();
void poll();  // call from loop()
bool connected();
std::string status();

}  // namespace hub::net
