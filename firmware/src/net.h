#pragma once
#include <string>

/// The van Wi-Fi (Starlink Mini). Off by default; checks for the network once a minute and joins
/// when it appears (docs/HUB.md, "Space Beam and the server"). While joined: mDNS `junohub.local` and the TCP console.
namespace hub::net {

void begin();
void poll();  // call from loop()
bool connected();
std::string status();
/// The van Wi-Fi in a word: "good", "fair", "weak"; empty when it isn't joined.
std::string signal();
/// Test (console "wifi cycles <n>"): n of the offline check, back to back, exactly as the hub does it every
/// minute while the van network is off (radio on, scan, radio fully off), logging internal memory every
/// 10. The hub is off Wi-Fi meanwhile and rejoins after; the log lines reach the server then.
void testCycles(int n);

}  // namespace hub::net
