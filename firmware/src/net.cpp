#include "log.h"
#include "net.h"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include <atomic>
#include <optional>

#include "clock.h"
#include "console.h"
#include "internet.h"
#include "ota.h"
#include "config.h"
#include "uptime.h"
#include "wifi_machine.h"

namespace hub::net {

namespace {
WifiMachine machine;  // when to scan, join and give up (lib/core, tested with a simulated clock)

std::atomic<bool> up{false}, known{false};  // for the other tasks: `machine` is the main loop's

/// The radio goes off once the internet task has let go of its socket, or this long after it was told.
constexpr Millis kLetGo = 2 * kSecond;
Millis offAskedAt = 0;  // 0: the radio isn't waiting to go off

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

bool scanning = false;

/// Starts a search for the van network. It takes 1 to 2 s, in the background: the main loop runs the commands too.
void startScan() {
    WiFi.mode(WIFI_STA);
    WiFi.scanNetworks(true, false, false, 120);
    scanning = true;
}

/// Once the search is over: whether the van network was seen, by name or by the router's address. Empty until then.
std::optional<bool> scanResult() {
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return std::nullopt;
    scanning = false;
    const String want = normalize(HUB_WIFI_SSID);
    bool found = false;
    for (int i = 0; i < n && !found; i++) {
        const bool byName = normalize(WiFi.SSID(i)) == want;
        const bool byRouter = WiFi.BSSIDstr(i).equalsIgnoreCase(HUB_WIFI_ROUTER_MAC);
        if (byName || byRouter) {
            joinSSID = WiFi.SSID(i);
            memcpy(joinBSSID, WiFi.BSSID(i), 6);
            joinChannel = WiFi.channel(i);
            log::info("wifi: found \"%s\" (by %s) %d dBm, ch %ld, router %s", joinSSID.c_str(),
                      byName ? "name" : "router address", WiFi.RSSI(i), long(joinChannel), WiFi.BSSIDstr(i).c_str());
            found = true;
        }
    }
    if (!found) console.printf("wifi: van network not seen (%d networks)\n", n);
    WiFi.scanDelete();
    return found;
}

/// Gives up the network: the radio goes off in poll(), never waiting here for what is still using it.
void letGo() {
    up = false;
    offAskedAt = nowMs();
}

void onConnected() {
    log::info("wifi: joined, %s, %d dBm, router %s", WiFi.localIP().toString().c_str(), WiFi.RSSI(),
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
    log::warn("wifi: van network gone, radio off");
    console.stopNetwork();
    ota::stopNetwork();
    MDNS.end();
    letGo();
}

int testLeft = 0, testDone = 0;

void logMemory(const char* what) {
    log::info("wifi test: %s, internal free %u KB, largest block %u KB, lowest %u KB", what,
              unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
              unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
              unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
}
}  // namespace

void testCycles(int n) {
    // The first check drops the connection; afterwards the machine finds it gone (onLost, once) and
    // rejoins on its usual schedule.
    testLeft = n, testDone = 0;
    letGo();
    logMemory("start");
}

void begin() {
    WiFi.persistent(false);
    WiFi.setHostname(HUB_HOSTNAME);
    radioOff();
}

void poll() {
    if (offAskedAt) {
        const bool idle = internet::idle();
        if (!idle && nowMs() - offAskedAt < kLetGo) return;
        if (!idle) log::warn("wifi: the server or the dish was still being reached as the radio went off");
        offAskedAt = 0;
        return radioOff();
    }
    if (testLeft > 0) {
        // One offline check, the same calls as the minute check below: scan (radio on), then radio off.
        if (!scanning) return startScan();
        if (!scanResult()) return;
        radioOff();
        testDone++, testLeft--;
        char what[32];
        snprintf(what, sizeof what, "after %d cycles", testDone);
        if (testDone % 10 == 0 || !testLeft) logMemory(what);
        return;  // the machine waits; afterwards it rejoins on its own schedule
    }
    using A = WifiMachine::Action;
    const Millis now = nowMs();
    const bool wasJoining = machine.state() == WifiMachine::State::joining;
    A a = A::none;
    if (scanning) {
        const auto seen = scanResult();
        if (!seen) return;
        a = machine.scanned(*seen, now);
    } else {
        a = machine.tick(now, WiFi.status() == WL_CONNECTED);
        if (a == A::scan) return startScan();
    }
    switch (a) {
        case A::join: WiFi.begin(joinSSID.c_str(), HUB_WIFI_PASSWORD, joinChannel, joinBSSID); break;
        case A::radioOff:
            if (wasJoining) log::warn("wifi: join failed (status %d), retry in a minute", int(WiFi.status()));
            radioOff();
            break;
        case A::connected: onConnected(); break;
        case A::lost: onLost(); break;
        default: break;
    }
    if (a == A::connected) up = true;  // last: the internet task starts at once
    known = machine.answered();
}

bool connected() { return up; }

bool answered() { return known; }

std::string signal() {
    if (!connected()) return "";
    const int dBm = WiFi.RSSI();
    return dBm >= -60 ? "good" : dBm >= -72 ? "fair" : "weak";
}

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
