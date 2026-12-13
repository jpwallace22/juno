#include "net.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "clock.h"
#include "console.h"
#include "ota.h"
#include "config.h"
#include "uptime.h"
#include "wifi_machine.h"

namespace hub::net {

namespace {
WifiMachine machine;  // when to scan, join and give up (lib/core, tested with a simulated clock)

void radioOff() {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
}

String joinSSID;  // the network name exactly as broadcast
uint8_t joinBSSID[6];
int32_t joinChannel = 0;

/// iPhones type a curly apostrophe (’) where a straight one (') is expected; treat them as equal.
String normalize(String s) {
    s.replace("\xE2\x80\x99", "'");
    s.replace("\xE2\x80\x98", "'");
    return s;
}

/// Scans (~1–2 s) for the van network, by name or by the router's address.
bool vanNetworkVisible() {
    WiFi.mode(WIFI_STA);
    int n = WiFi.scanNetworks(false, false, false, 120);
    const String want = normalize(HUB_WIFI_SSID);
    bool found = false;
    for (int i = 0; i < n && !found; i++) {
        const bool byName = normalize(WiFi.SSID(i)) == want;
        const bool byRouter = WiFi.BSSIDstr(i).equalsIgnoreCase(HUB_WIFI_ROUTER_MAC);
        if (byName || byRouter) {
            joinSSID = WiFi.SSID(i);
            memcpy(joinBSSID, WiFi.BSSID(i), 6);
            joinChannel = WiFi.channel(i);
            console.printf("wifi: found \"%s\" (by %s) %d dBm, ch %ld, router %s\n", joinSSID.c_str(),
                           byName ? "name" : "router address", WiFi.RSSI(i), long(joinChannel),
                           WiFi.BSSIDstr(i).c_str());
            found = true;
        }
    }
    if (!found) console.printf("wifi: van network not seen (%d networks)\n", n);
    WiFi.scanDelete();
    return found;
}

void onConnected() {
    console.printf("wifi: joined, %s, %d dBm, router %s\n", WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                   WiFi.BSSIDstr().c_str());
    if (MDNS.begin(HUB_HOSTNAME)) {
        MDNS.addService("telnet", "tcp", 23);
        MDNS.enableArduino(3232, true);  // firmware updates (password-protected)
    }
    ota::startNetwork();
    console.startNetwork();
    clock::sync();
    console.printf("wifi: console on %s.local:23 (nc %s.local 23)\n", HUB_HOSTNAME, HUB_HOSTNAME);
}

void onLost() {
    console.printf("wifi: van network gone, radio off\n");
    console.stopNetwork();
    ota::stopNetwork();
    MDNS.end();
    radioOff();
}
}  // namespace

void begin() {
    WiFi.persistent(false);
    WiFi.setHostname(HUB_HOSTNAME);
    radioOff();
}

void poll() {
    using A = WifiMachine::Action;
    const Millis now = nowMs();
    const bool wasJoining = machine.state() == WifiMachine::State::joining;
    A a = machine.tick(now, WiFi.status() == WL_CONNECTED);
    if (a == A::scan) a = machine.scanned(vanNetworkVisible(), now);
    switch (a) {
        case A::join: WiFi.begin(joinSSID.c_str(), HUB_WIFI_PASSWORD, joinChannel, joinBSSID); break;
        case A::radioOff:
            if (wasJoining) console.printf("wifi: join failed (status %d), retry in a minute\n", int(WiFi.status()));
            radioOff();
            break;
        case A::connected: onConnected(); break;
        case A::lost: onLost(); break;
        default: break;
    }
}

bool connected() { return machine.state() == WifiMachine::State::connected; }

std::string status() {
    char buf[96];
    switch (machine.state()) {
        case WifiMachine::State::off: return "wifi off";
        case WifiMachine::State::joining: return "wifi joining";
        case WifiMachine::State::connected:
            snprintf(buf, sizeof buf, "wifi %s %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
            return buf;
    }
    return "";
}

}  // namespace hub::net
