// Juno Hub: BLE scanner + battery/heater visits over GATT + van Wi-Fi, with a console on USB serial
// and on junohub.local:23 while on Wi-Fi. Prints a report every 10 s; type "help". See docs/HUB.md.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/idf_additions.h>

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <string>

#include "ble_link.h"
#include "bthome.h"
#include "console.h"
#include "gatt.h"
#include "net.h"
#include "ota.h"
#include "radio.h"
#include "clock.h"
#include "crash_report.h"
#include "keep.h"
#include "memory_watch.h"
#include "command_id.h"
#include "commands.h"
#include "config.h"
#include "device_table.h"
#include "uptime.h"
#include "uplink.h"
#include "dish.h"
#include "history.h"
#include "internet.h"
#include "log.h"
#include "longest_waits.h"
#include "messages.h"
#include "mock.h"
#include "modes.h"
#include "problem_watch.h"
#include "roof_fan.h"
#include "state.h"
#include "mopeka.h"
#include "redodo.h"
#include "secrets.h"
#include "screen.h"
#include "sensors.h"
#include "settings.h"
#include "data_usage.h"
#include "velit.h"
#include "waits.h"
#include "victron.h"

using namespace juno;

namespace hub {
std::mutex stateMu;
VanState state;
}  // namespace hub

namespace {

constexpr hub::Millis kPrintEvery = 10 * hub::kSecond;
constexpr hub::Millis kFirstVisitAfter = 15 * hub::kSecond;  // the scanner has found the devices by then
constexpr hub::Millis kHoldRetryEvery = 15 * hub::kSecond;   // a held device we couldn't connect to

// Watching or idle (lib/core/modes.h, docs/HUB.md, "Watching and idle").
hub::ModeMachine modes;
volatile bool skipGrace = false;  // console "idle"
// The devices' task only, like everything that connects to them (devicesTask).
hub::gatt::Link batteryLink(hub::gatt::Kind::battery), heaterLink(hub::gatt::Kind::heater);

// The battery's and heater's addresses (with their type) as last seen by the scanner.
std::mutex addrMu;
NimBLEAddress batteryAddr, heaterAddr;
volatile bool scanPaused = false;
std::atomic<bool> devicesStop{false}, devicesStopped{false};  // a firmware update is starting (stopDevices)
volatile bool logBTHome = false;                              // console "log bthome on|off"

std::mutex mu;
// One report line per van device; other people's devices are never stored (lib/core, tested).
// The van's devices (secrets.h). The only ones the scan hears: they're the radio's filter (setup()).
const char* const kKnownMacs[] = {BATTERY_MAC, SOLAR_MAC, HEATER_MAC, PROPANE_MAC, FRIDGE_MAC, FAN_MAC};
hub::DeviceTable devices({BATTERY_MAC, SOLAR_MAC, HEATER_MAC, PROPANE_MAC, FRIDGE_MAC, FAN_MAC});
uint32_t advertCount = 0;
volatile int scanTestLeft = 0;  // the scan test's stops to go (scanTestPoll)

bool ours(const std::string& mac) { return devices.isOurs(mac); }

void record(const std::string& mac, const char* kind, const std::string& name, const std::string& text, int rssi) {
    std::lock_guard<std::mutex> lock(mu);
    devices.record(mac, kind, name, text, rssi, hub::nowMs());
}

std::string fmt(const char* f, ...) {
    char buf[200];
    va_list args;
    va_start(args, f);
    vsnprintf(buf, sizeof buf, f, args);
    va_end(args);
    return buf;
}

bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

class ScanCallbacks : public NimBLEScanCallbacks {
    void onResult(const NimBLEAdvertisedDevice* d) override {
        advertCount++;
        if (scanTestLeft > 0) delay(5);  // the scan test widens the window a stop can land in
        const std::string mac = d->getAddress().toString();
        if (mac == BATTERY_MAC || mac == HEATER_MAC) {
            std::lock_guard<std::mutex> lock(addrMu);
            (mac == BATTERY_MAC ? batteryAddr : heaterAddr) = d->getAddress();
        }
        const int rssi = d->getRSSI();
        const std::string name = d->haveName() ? d->getName() : "";

        if (d->haveManufacturerData()) {
            const std::string m = d->getManufacturerData();
            if (mac == FAN_MAC) {
                hub::rooffan::heard(reinterpret_cast<const uint8_t*>(m.data()), m.size(), rssi);
                return record(mac, "fan", name, "", rssi);
            }
            if (m.size() >= 2) {
                const uint16_t company = uint8_t(m[0]) | uint8_t(m[1]) << 8;
                const auto* p = reinterpret_cast<const uint8_t*>(m.data()) + 2;
                const size_t n = m.size() - 2;

                if (company == victron::kCompanyID) {
                    auto r = victron::decode(p, n, VICTRON_KEY);
                    if (r.error == victron::Error::none) {
                        {
                            std::lock_guard<std::mutex> lock(hub::stateMu);
                            hub::state.solar = r.solar;
                            hub::state.solarAt = hub::nowMs();
                        }
                        const auto& s = r.solar;
                        record(
                            mac, "solar", name,
                            fmt("%s  %.2f V  %.1f A  %d W  today %d Wh  (model %04X)",
                                s.chargeState ? victron::chargeStateName(*s.chargeState) : "-", s.volts.value_or(NAN),
                                s.amps.value_or(NAN), s.pvW.value_or(-1), s.yieldWh.value_or(-1), r.model),
                            rssi);
                    }
                    return;
                }
                if (company == mopeka::kCompanyID && n == 10) {
                    if (auto r = mopeka::decode(p, n)) {
                        // The tank's sensor: by address, or by the Mopeka ID in settings.
                        const std::string chosen = hub::settings::propaneSensor();
                        if (mac == PROPANE_MAC || (!chosen.empty() && chosen == r->sensorID)) {
                            std::lock_guard<std::mutex> lock(hub::stateMu);
                            hub::state.propane = r;
                            hub::state.propaneAt = hub::nowMs();
                            if (r->levelTrusted()) {
                                hub::state.propaneTrustedMM = r->levelMM;
                                hub::state.propaneTrustedAt = hub::nowMs();
                            }
                        }
                        record(mac, "propane", name,
                               fmt("%.0f mm  %d★%s  %d °C  %.2f V  id %s  tilt %+.3f/%+.3f G%s", r->levelMM, r->quality,
                                   r->levelTrusted() ? "" : " (unsure)", r->temperatureC, r->batteryVolts, r->sensorID,
                                   r->tiltX, r->tiltY, r->syncPressed ? "  SYNC" : ""),
                               rssi);
                        return;
                    }
                }
            }
        }

        for (uint8_t i = 0; i < d->getServiceDataCount(); i++) {
            if (d->getServiceDataUUID(i) != NimBLEUUID(uint16_t(bthome::kServiceUUID))) continue;
            const std::string sd = d->getServiceData(i);
            auto r = bthome::decode(reinterpret_cast<const uint8_t*>(sd.data()), sd.size());
            if (logBTHome)
                hub::console.printf("bthome %s %d dBm \"%s\" %u bytes, error %d%s\n", mac.c_str(), rssi, name.c_str(),
                                    unsigned(sd.size()), int(r.error), mac == FRIDGE_MAC ? "  (fridge)" : "");
            if (r.error == bthome::Error::encrypted) {
                record(mac, "fridge", name, "encrypted (passkey set in the Shelly app)", rssi);
            } else if (r.error == bthome::Error::none) {
                const auto& o = r.reading;
                if (mac == FRIDGE_MAC && o.temperatureC) {
                    std::lock_guard<std::mutex> lock(hub::stateMu);
                    hub::state.fridge = o;
                    hub::state.fridgeAt = hub::nowMs();
                }
                // A packet with only the button press keeps the last full reading.
                if (o.temperatureC)
                    record(mac, "fridge", name,
                           fmt("%.1f °F  %.0f %%RH  battery %d %%  packet %d", *o.temperatureC * 9 / 5 + 32,
                               o.humidityPercent.value_or(NAN), o.batteryPercent.value_or(-1), o.packetID.value_or(-1)),
                           rssi);
                else record(mac, "fridge", name, "", rssi);
            }
            return;
        }

        if (mac == BATTERY_MAC || startsWith(name, redodo::kNamePrefix)) record(mac, "battery", name, "", rssi);
        else if (mac == HEATER_MAC || startsWith(name, velit::kNamePrefix)) record(mac, "heater", name, "", rssi);
    }

    void onScanEnd(const NimBLEScanResults&, int reason) override {
        if (scanPaused) return;
        hub::log::warn("scan ended (reason %d), restarting", reason);
        NimBLEDevice::getScan()->start(0, true, true);  // keep the list (see setup)
    }
} scanCallbacks;

const char* resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power on";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "crash";
        case ESP_RST_INT_WDT: return "interrupt watchdog";
        case ESP_RST_TASK_WDT: return "task watchdog";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_USB: return "usb";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        default: return "other";
    }
}

void printReport() {
    const hub::Millis now = hub::nowMs();
    const unsigned long up = (unsigned long)(now / hub::kSecond);
    hub::console.printf(
        "\n--- up %02lu:%02lu:%02lu · %lu adverts · heap %lu KB (internal %lu KB) · PSRAM %lu/%lu KB free · "
        "lowest %lu KB · %.1f °C · reset: %s · %s\n",
        up / 3600, up / 60 % 60, up % 60, (unsigned long)advertCount, (unsigned long)(ESP.getFreeHeap() / 1024),
        (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned long)(ESP.getFreePsram() / 1024), (unsigned long)(ESP.getPsramSize() / 1024),
        (unsigned long)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024), temperatureRead(), resetReason(),
        (std::string(
#ifdef HUB_BENCH
             "BENCH (mock van data) · "
#endif
             ) +
         hub::net::status() + " · " + hub::uplink::status() +
         (hub::ota::pendingVerify() ? " · new firmware unconfirmed" : "")
#ifdef HUB_TEST_BAD_SERVER
         + " · ROLLBACK TEST BUILD"
#endif
         )
            .c_str());

    {
        char clk[24];
        hub::clock::format(hub::clock::synced() ? uint32_t(time(nullptr)) : 0, clk, sizeof clk);
        hub::console.printf("dish     %s  (%s, history %u min)\n", hub::dish::describe().c_str(), clk,
                            unsigned(hub::history::count()));
        hub::console.printf("usage    %s\n", hub::usage::describe().c_str());
        hub::console.printf("internet task stack free %u B\n", hub::internet::stackFree());
    }
    hub::console.printf("sensors  %s\n", hub::sensors::describe().c_str());
#ifdef HUB_BENCH
    hub::console.printf("%s\n", hub::mock::describe().c_str());
#endif
    std::lock_guard<std::mutex> lock(mu);
    for (const auto& d : devices.lines()) {
        if (!d.count) continue;
        hub::console.printf("%-8s %s  %4d dBm (avg %4ld, %5lu heard, %3llds ago)  %-22s %s\n", d.kind.c_str(),
                            d.mac.c_str(), d.rssi, d.rssiSum / long(d.count), (unsigned long)d.count,
                            (long long)hub::ageS(d.heardAt, now), d.name.c_str(), d.text.c_str());
    }
}

void setText(const char* mac, const std::string& text) {
    std::lock_guard<std::mutex> lock(mu);
    devices.setText(mac, text);
}

using hub::gatt::pauseScan;
using hub::gatt::resumeScan;

// Test (console "scan cycles <n>"): the scan stopped and restarted n times, as the battery and heater
// visits do, with adverts flowing 50-500 ms between stops. The 2026-12-21 crash came from a stop landing
// inside a scan callback (docs/HUB.md, "Seeing what happened"); during the test each callback lingers 5 ms, so a
// stop lands inside one far more often than the ~0.1 ms it takes normally.
int scanTestDone = 0;

void scanTestPoll() {
    if (scanTestLeft <= 0) return;
    const hub::radio::Turn turn(hub::radio::For::test);
    pauseScan();
    delay(esp_random() % 20);
    resumeScan();
    delay(50 + esp_random() % 450);  // adverts flow between stops, as they do between visits
    scanTestDone++, scanTestLeft--;
    if (scanTestDone % 500 == 0 || !scanTestLeft)
        hub::log::info("scan test: %d stops and restarts, %lu adverts so far", scanTestDone,
                       (unsigned long)advertCount);
}

NimBLEAddress addr(NimBLEAddress& a) {
    std::lock_guard<std::mutex> lock(addrMu);
    return a;
}

/// Stores a battery or heater result in the state store and the device report. `quiet`: only print
/// failures (reads on a held link happen every 5 s).
void store(const char* label, const char* mac, const hub::gatt::Visit& v, bool quiet = false) {
    // To the log when a device starts failing or the reason changes, and when it reads again (not every
    // 5 s while it keeps failing); everything else to the console as before.
    static std::map<std::string, std::string> failing;  // label -> last failure
    std::string& last = failing[label];
    if (!v.ok && v.text != last) hub::log::warn("%s: %s  (%lu ms)", label, v.text.c_str(), (unsigned long)v.ms);
    else if (v.ok && !last.empty()) hub::log::info("%s: reading again (%s)", label, v.text.c_str());
    else if (!quiet || !v.ok) hub::console.printf("%s: %s  (%lu ms)\n", label, v.text.c_str(), (unsigned long)v.ms);
    last = v.ok ? "" : v.text;
    {
        std::lock_guard<std::mutex> lock(hub::stateMu);
        if (v.battery) hub::state.battery = v.battery, hub::state.batteryAt = hub::nowMs();
        if (v.heater) {
            hub::state.heater = v.heater;
            if (v.heaterSensors) hub::state.heaterSensors = v.heaterSensors;
            hub::state.heaterAt = hub::nowMs();
        }
    }
    setText(mac, (v.ok ? "" : "last read failed: ") + v.text);
}

/// Connects, with the scan stopped. The radio is held for that alone: the fan's task may need it to reach its board.
bool openLink(hub::gatt::Link& link, const NimBLEAddress& a, std::string& why, bool forPress = false) {
    hub::ota::feed();
    // Closing the last connection only begins it, and the device can't be connected to again until it's gone (2.56 s at
    // most, when the device has stopped answering).
    ble_gap_conn_desc old;
    for (int i = 0; i < 300 && ble_gap_conn_find_by_addr(a.getBase(), &old) == 0; i++) delay(10);
    hub::ota::feed();
    const hub::radio::Turn turn(forPress ? hub::radio::For::press : hub::radio::For::reading);
    pauseScan();
    const bool ok = link.open(a, why);
    resumeScan();
    hub::ota::feed();
    return ok;
}

hub::Millis heaterCameIn = 0;  // the heater command being run, until its first frame (the devices' task only)
/// The heater is about to be sent a command: how long it waited for that.
void heaterReached() {
    if (heaterCameIn) hub::longestWaits.add(hub::LongestWaits::Kind::press, hub::nowMs() - heaterCameIn);
    heaterCameIn = 0;
}

void runHeaterCommands();

/// One visit: connect, read or command, disconnect.
hub::gatt::Visit visitOnce(const char* label, const char* mac, NimBLEAddress a, hub::gatt::Link& link,
                           const std::vector<uint8_t>* frame = nullptr) {
    hub::gatt::Visit v;
    if (a.isNull()) {
        v.text = "not heard yet";
        hub::console.printf("%s: not heard yet\n", label);
        return v;
    }
    const uint32_t start = millis();
    if (openLink(link, a, v.text, frame != nullptr)) {
        if (frame) heaterReached();
        else runHeaterCommands();  // one that came in meanwhile goes before the reading
        v = frame ? link.command(*frame) : link.read();
        link.close();
    }
    v.ms = millis() - start;
    store(label, mac, v);
    return v;
}

/// A device held open while watching: connects if needed, then reads every 5 s.
struct Held {
    hub::gatt::Link& link;
    const char* label{};
    const char* mac{};
    // cppcheck-suppress uninitMemberVarNoCtor ; a reference is always set
    NimBLEAddress& seen;  // as last seen by the scanner
    hub::Millis lastRead = 0, lastTry = 0;
    bool failing = false;           // logged once, until it connects
    std::atomic<bool> held{false};  // for the other tasks: the link itself is this one's

    void poll(hub::Millis now) {
        if (!link.isOpen()) {
            held = false;
            if (lastTry && now - lastTry < kHoldRetryEvery) return;
            lastTry = now;
            const NimBLEAddress a = addr(seen);
            if (a.isNull()) return;
            std::string why;
            const bool ok = openLink(link, a, why);
            if (ok) hub::log::info("%s: holding (watching)", label);
            else if (!failing) hub::log::warn("%s: can't connect: %s; trying again every few s", label, why.c_str());
            failing = !ok, held = ok;
            if (!ok) return setText(mac, "can't hold: " + why);
            lastRead = 0;
        }
        if (lastRead && now - lastRead < hub::kWatchingReadEvery) return;
        runHeaterCommands();  // one that came in meanwhile goes before the reading
        lastRead = now;
        store(label, mac, link.read(), true);
    }

    void release() {
        held = false;
        if (!link.isOpen()) return;
        link.close();
        hub::log::info("%s: released", label);
    }
};
Held heldBattery{batteryLink, "battery", BATTERY_MAC, batteryAddr};
Held heldHeater{heaterLink, "heater", HEATER_MAC, heaterAddr};

void visitAll() {
    if (batteryLink.isOpen()) store("battery", BATTERY_MAC, batteryLink.read());
    else visitOnce("battery", BATTERY_MAC, addr(batteryAddr), batteryLink);
    runHeaterCommands();  // a command goes before the next device
    if (devicesStop) return;
    if (heaterLink.isOpen()) store("heater", HEATER_MAC, heaterLink.read());
    else visitOnce("heater", HEATER_MAC, addr(heaterAddr), heaterLink);
}

/// Sends one heater frame: on the held link while watching, else in a visit of its own.
hub::gatt::Visit sendHeater(const std::vector<uint8_t>& frame) {
    if (heaterLink.isOpen()) {
        heaterReached();
        hub::gatt::Visit v = heaterLink.command(frame);
        store("heater", HEATER_MAC, v);
        return v;
    }
    return visitOnce("heater", HEATER_MAC, addr(heaterAddr), heaterLink, &frame);
}

/// A heater command, sent exactly as given: any of
/// {"on": bool, "thermostat": bool}, {"thermostat": bool}, {"temp": n}, {"gear": n}, in that order.
hub::uplink::CommandResult remoteHeater(const std::string& json) {
    hub::uplink::CommandResult r;
    JsonDocument d;
    if (deserializeJson(d, json)) return r.why = "bad command", r;
    std::vector<std::vector<uint8_t>> frames;
    const bool thermostat = d["thermostat"] | true;
    if (d["on"].is<bool>()) frames.push_back(d["on"].as<bool>() ? velit::turnOn(thermostat) : velit::turnOff());
    else if (d["thermostat"].is<bool>()) frames.push_back(velit::setMode(thermostat));
    if (d["temp"].is<int>()) frames.push_back(velit::setTemp(uint8_t(d["temp"].as<int>())));
    if (d["gear"].is<int>()) frames.push_back(velit::setGear(uint8_t(d["gear"].as<int>())));
    if (frames.empty()) return r.why = "nothing to do", r;

    hub::gatt::Visit v;
    for (const auto& f : frames) {
        hub::ota::feed();
        v = sendHeater(f);
        if (!v.ok) return r.why = "heater-not-responding", r;
    }
    r.ok = true;
    if (v.heater) {
        JsonDocument h;
        h["state"] = v.heater->machineState;
        h["on"] = v.heater->isOn();
        h["thermo"] = v.heater->thermostatMode;
        h["set"] = v.heater->setTemp;
        h["gear"] = v.heater->gear;
        h["fault"] = v.heater->fault;
        serializeJson(h, r.heaterJson);
    }
    return r;
}

// ---- The devices' task
//
// Everything that connects to the battery and heater. A connection takes a second or two, 5 when it fails, and a
// heater command longer: on a task of its own none of that holds up the main loop, and so a fan command.

struct HeaterCommand {
    std::string id, json;
    hub::uplink::Answered answered;
    hub::Millis at = 0;
    hub::uplink::CommandResult result;
};
std::mutex heaterMu;  // the next two
std::deque<HeaterCommand> heaterAsked, heaterAnswered;
std::atomic<bool> visitWanted{false};  // console "visit"
std::atomic<bool> devicesWorking{false};
TaskHandle_t devicesHandle = nullptr;          // null: it couldn't start
bool restartWanted = false;                    // console "restart"
constexpr uint32_t kDevicesStack = 10 * 1024;  // in PSRAM: internal RAM is the scarce one. So it must not write flash.

/// Runs the heater commands that are waiting, in the order they came.
void runHeaterCommands() {
    while (!devicesStop) {
        HeaterCommand c;
        {
            std::lock_guard<std::mutex> lock(heaterMu);
            if (heaterAsked.empty()) return;
            c = std::move(heaterAsked.front());
            heaterAsked.pop_front();
        }
        hub::ota::feed();
        heaterCameIn = c.at;
        c.result = remoteHeater(c.json);
        heaterCameIn = 0;
        std::lock_guard<std::mutex> lock(heaterMu);
        heaterAnswered.push_back(std::move(c));
    }
}

void devicesTask(void*) {
    esp_task_wdt_add(nullptr);  // as the main loop: stuck for a minute, the hub restarts
    bool held = false, firstVisit = true;
    hub::Millis lastVisit = 0;
    while (true) {
        hub::ota::feed();
        if (devicesStop) {
            devicesStopped = true;
            delay(500);
            continue;
        }
        devicesWorking = true;
        runHeaterCommands();
        const bool hold = hub::watching();
        if (held && !hold) {
            heldBattery.release();
            heldHeater.release();
            lastVisit = hub::nowMs();  // just read; the next visit is 5 min away
            firstVisit = false;
        }
        held = hold;
        const hub::Millis now = hub::nowMs();
        if (visitWanted.exchange(false)) {
            visitAll();
        } else if (hold) {
            heldBattery.poll(now);
            runHeaterCommands();  // a command goes before the next device
            if (!devicesStop) heldHeater.poll(hub::nowMs());
        } else if (firstVisit ? now > kFirstVisitAfter : now - lastVisit >= hub::kIdleVisitEvery) {
            firstVisit = false;
            lastVisit = now;
            visitAll();
        }
        devicesWorking = false;
        delay(20);
    }
}

/// The heater's answers, from the main loop: the server's and Bluetooth's links are its.
void sendHeaterAnswers() {
    std::deque<HeaterCommand> done;
    {
        std::lock_guard<std::mutex> lock(heaterMu);
        done.swap(heaterAnswered);
    }
    for (const auto& c : done) {
        const double s = (hub::nowMs() - c.at) / 1000.0;
        if (c.result.ok) hub::log::info("cmd %s: done in %.1f s", c.id.c_str(), s);
        else hub::log::warn("cmd %s: failed after %.1f s: %s", c.id.c_str(), s, c.result.why.c_str());
        c.answered(c.result);
    }
}

/// Whether the battery and heater are being worked on, or a heater command waits or hasn't been answered. An update or
/// a restart waits until not: either would cut a command short.
bool devicesBusy() {
    std::lock_guard<std::mutex> lock(heaterMu);
    return devicesWorking || !heaterAsked.empty() || !heaterAnswered.empty();
}

/// A firmware update is starting, so no heater command is under way (devicesBusy). A reading or a connection may have
/// begun just now: it finishes. Short, since the Mac waits only 10 s for the hub to fetch the update.
void stopDevices() {
    devicesStop = true;
    if (!devicesHandle) return;
    for (int i = 0; i < 100 && !devicesStopped; i++) delay(50);
    if (!devicesStopped) hub::log::warn("battery and heater: still busy as the update starts");
}

/// Every command, wherever it's from: the server, Bluetooth, the hub's screen or its console. Its lines in the log carry
/// its id (`task trace`). The fan's own say when it got there (roof_fan.cpp). Main loop only, and never waits.
void remote(const hub::uplink::Command& c, const hub::uplink::Answered& answered) {
    const bool fan = !c.fan.empty();
    const std::string id = hub::shortId(c.id.empty() ? hub::uplink::newCommandId() : c.id);
    hub::log::info("cmd %s: %s %s from %s", id.c_str(), fan ? "fan" : "heater", (fan ? c.fan : c.heater).c_str(),
                   c.from.c_str());
    const hub::Millis now = hub::nowMs(), at = c.at ? c.at : now;
    if (c.made && hub::isLate(*c.made, now)) {
        hub::uplink::CommandResult late;
        late.why = "late";
        hub::log::warn("cmd %s: refused: made %.1f s ago", id.c_str(), (double(now) - double(*c.made)) / 1000);
        return answered(late);
    }
    if (!fan) {
        HeaterCommand h{id, c.heater, answered, at, {}};
        std::lock_guard<std::mutex> lock(heaterMu);
#ifdef HUB_BENCH
        h.result = hub::mock::heater(c.heater);
        return heaterAnswered.push_back(std::move(h));
#endif
        if (devicesHandle) return heaterAsked.push_back(std::move(h));
        h.result.why = "heater-not-responding";  // no task to run it: it fails now
        return heaterAnswered.push_back(std::move(h));
    }
    const hub::uplink::CommandResult r = hub::rooffan::command(id, c.fan, at);
    if (!r.ok) hub::log::warn("cmd %s: failed: %s", id.c_str(), r.why.c_str());
    answered(r);
}

/// Who's looking, and so keeps the hub reading every 5 s; empty when nobody is.
std::string watchers() {
    std::string who = hub::ble::watchers();
    auto add = [&](const char* name) { who += (who.empty() ? "" : ", ") + std::string(name); };
    if (hub::uplink::live()) add("Juno through the server");
    if (hub::screen::isAwake()) add("the screen");
    return who;
}

void printHelp() {
    hub::console.println(
        "commands:\n"
        "  visit                     read battery and heater now\n"
        "  heater on [manual]        start (thermostat mode unless 'manual')\n"
        "  heater off\n"
        "  heater mode thermo|manual\n"
        "  heater temp <n>           set temperature (heater's unit)\n"
        "  heater gear <n>           set gear (manual mode)\n"
        "  dish                      read Starlink now, and its data usage\n"
        "  sign-in <cookies>         save a new Starlink sign-in (task hub:sign-in sends it)\n"
        "  history [n]               last n per-minute samples (default 10)\n"
        "  log gatt on|off           show each GATT step\n"
        "  log bthome on|off         show every BTHome (fridge-type) broadcast\n"
        "  test watchdog             freeze the loop to prove the watchdog restarts the hub\n"
        "  report                    print the report now\n"
        "  mode                      watching or idle, who's watching, held links\n"
        "  restart                   restart the hub\n"
        "  idle                      screen off and skip the grace: idle now (testing)\n"
        "  settings                  show the hub's settings\n"
        "  fan                       the roof fan: its board, the link and the card\n"
        "  fan calibrate             measure its ten speeds, about a minute: RUNS THE FAN\n"
        "  fan release|take          leave its board to the Mac for ten minutes; take it back\n"
        "  fan {\"mode\":\"vent\"}       a command as Juno sends it: the REAL fan\n"
        "  propane full [mm]         set the tank's full mark (no number: the current level)\n"
        "  fan stress <n>            test: n writes to the fan's board while it's reporting; presses nothing (12/24 crash)\n"
        "  ble retry                 test: rebuild the Bluetooth broadcast as after a failed connection\n"
        "  scan cycles <n>           test: stop and restart the Bluetooth scan n times (the 12/21 crash)\n"
        "  keep on|off               keep the history, log and clock through a restart (default on)\n"
        "  memory                    memory now and the last 2 hours (the 24 h record survives restarts)\n"
        "  waits                     the longest the main loop, the radio and a command have waited (since the last hourly line)\n"
        "  crash                     the crash report in flash (the last crash's, whatever its age)\n"
        "  wifi cycles <n>           test: n offline Wi-Fi checks back to back, memory logged (drops Wi-Fi)\n"
        "  tilt zero                 call the van's current tilt level (report shows degrees from it)\n"
        "  propane sensor <ID>       which Mopeka sensor is the tank (6 hex digits)\n"
        "  problems                  active problems (problem kinds: the catalogue)\n"
        "  problem raise|clear <key> test a notification on demand (problem release <key> ends it)"
        "\n  clients                   Juno apps connected over Bluetooth"
        "\n  screen [reset|stress <s>] screen measurements"
        "\n  screen page <name>        show a page, as a tap would (dashboard, heater, notifications, level, fan, settings, beam)"
        "\n  touch log on|off          print where each touch lands");
}

void handleCommand(const std::string& input) {
    std::string line = input;
    while (!line.empty() && isspace(uint8_t(line.back()))) line.pop_back();
    if (line.empty()) return;
    if (line.rfind("sign-in ", 0) == 0) {  // a secret: before the line is repeated
        hub::console.printf("sign-in: %s\n", hub::usage::signIn(line.substr(8)).c_str());
        return;
    }
    hub::console.printf("> %s\n", line.c_str());
    int n = 0;
    if (line == "help") return printHelp();
    if (hub::problems::handleCommand(line)) return;
    if (hub::rooffan::handleCommand(line)) return;
    if (line == "report") return printReport();
#ifdef HUB_BENCH
    if (line == "visit") return hub::console.println("bench: no visits, the battery and heater are mock data");
#else
    if (line == "visit") return void(visitWanted = true);
#endif
    if (line == "restart") return void(restartWanted = true);  // loop()
    if (line == "mode") {
        const bool w = modes.mode() == hub::Mode::watching;
        const std::string who = watchers();
        hub::console.printf("mode: %s%s; watchers: %s; battery %s, heater %s\n", w ? "watching" : "idle",
                            w && modes.inGrace() ? " (grace)" : "", who.empty() ? "none" : who.c_str(),
                            heldBattery.held ? "held" : "free", heldHeater.held ? "held" : "free");
        if (devicesHandle)
            hub::console.printf("battery and heater: task stack free %u B\n",
                                unsigned(uxTaskGetStackHighWaterMark(devicesHandle)));
        return;
    }
    if (line == "idle") {
        hub::screen::sleepNow();
        skipGrace = true;  // once nobody is watching (the screen goes off on its own task)
        hub::console.printf("idle: screen off, grace skipped (a Juno client or the server's live view still counts)\n");
        return;
    }
    if (line == "settings") return void(hub::console.printf("settings: %s\n", hub::settings::json().c_str()));
    if (int n; sscanf(line.c_str(), "scan cycles %d", &n) == 1 && n > 0) {
        scanTestLeft = n, scanTestDone = 0;
        hub::log::info("scan test: %d stops and restarts", n);
        return;
    }
    if (line == "keep on" || line == "keep off") {
        hub::settings::edit(line == "keep on" ? R"({"keep":true})" : R"({"keep":false})", "console");
        return void(hub::console.printf("keep: %s from the next restart\n", line == "keep on" ? "on" : "off"));
    }
    if (line == "memory") return void(hub::console.printf("memory: %s\n", hub::memwatch::describe().c_str()));
    if (line == "waits") return void(hub::console.printf("waits: %s\n", hub::longestWaits.describe().c_str()));
    if (line == "crash") return void(hub::console.printf("crash: %s\n", hub::crashreport::describe().c_str()));
    if (int n; sscanf(line.c_str(), "wifi cycles %d", &n) == 1 && n > 0) {
        hub::console.printf("wifi test: %d offline checks; the console drops now, the log reaches the server after\n",
                            n);
        return hub::net::testCycles(n);
    }
    if (line == "tilt zero") {
        if (!hub::sensors::setLevel("console")) hub::console.printf("tilt: no reading yet\n");
        return;
    }
    if (line == "propane full") {
        // "Set as full", right after a refill: the hub's own current reading becomes 100 %.
        std::optional<double> mm;
        {
            std::lock_guard<std::mutex> lock(hub::stateMu);
            mm = hub::state.propaneTrustedMM;
        }
        if (!mm) return void(hub::console.printf("propane: no confident reading yet\n"));
        char json[48];
        snprintf(json, sizeof json, "{\"propaneFullMM\":%.1f}", *mm);
        hub::settings::edit(json, "console");
        return;
    }
    if (double mm; sscanf(line.c_str(), "propane full %lf", &mm) == 1) {
        char json[48];
        snprintf(json, sizeof json, "{\"propaneFullMM\":%.1f}", mm);
        hub::settings::edit(json, "console");
        return;
    }
    if (char id[16]; sscanf(line.c_str(), "propane sensor %15s", id) == 1) {
        hub::settings::edit(std::string("{\"propaneSensor\":\"") + id + "\"}", "console");
        return;
    }
    if (line == "touch log on" || line == "touch log off") {
        hub::screen::setTouchLog(line.back() == 'n');
        return void(hub::console.printf("touch log %s\n", line.back() == 'n' ? "on" : "off"));
    }
    if (int x = 0, y = 0, ms = 0; sscanf(line.c_str(), "touch hold %d %d %d", &x, &y, &ms) == 3) {
        hub::screen::finger(x, y, uint32_t(ms));
        return void(hub::console.printf("touch: a finger at %d, %d for %d ms\n", x, y, ms));
    }
    if (line == "ble retry") return hub::ble::testRetry();
    if (line == "clients") return void(hub::console.printf("clients: %s\n", hub::ble::describe().c_str()));
    if (line == "screen") return void(hub::console.printf("screen: %s\n", hub::screen::describe().c_str()));
    if (line == "screen reset") return hub::screen::resetStats(), void(hub::console.printf("screen: stats reset\n"));
    if (line.rfind("screen page ", 0) == 0) {
        if (!hub::screen::page(line.substr(12)))
            hub::console.printf(
                "screen: no page \"%s\" (dashboard, heater, notifications, level, fan, settings, beam)\n",
                line.substr(12).c_str());
        return;
    }
    if (sscanf(line.c_str(), "screen stress %d", &n) == 1) {
        hub::screen::stress(uint32_t(n));
        hub::console.printf("screen: redrawing everything every 100 ms for %d s\n", n);
        return;
    }
    if (line == "test watchdog") {
        hub::console.printf("blocking the loop for 70 s; the watchdog should restart the hub at 60 s\n");
        delay(70'000);
        hub::console.printf("still here: the watchdog did NOT fire\n");
        return;
    }
    if (line == "dish") {
        hub::dish::askNow();
        hub::usage::askNow();
        return;
    }
    if (line.rfind("history", 0) == 0) {
        int want = 10;
        sscanf(line.c_str(), "history %d", &want);
        const size_t total = hub::history::count();
        hub::console.printf("history: %u samples (one a minute, newest last)\n", unsigned(total));
        for (int i = std::min<int>(want, int(total)) - 1; i >= 0; i--) {
            hub::Sample smp;
            if (hub::history::at(size_t(i), smp)) hub::console.printf("  %s\n", hub::history::describe(smp).c_str());
        }
        return;
    }
    if (line == "log bthome on" || line == "log bthome off") {
        logBTHome = line.back() == 'n';
        hub::console.printf("bthome log %s\n", logBTHome ? "on" : "off");
        return;
    }
    if (line == "log gatt on" || line == "log gatt off") {
        hub::gatt::stepLog = line.back() == 'n';
        hub::console.printf("gatt step log %s\n", hub::gatt::stepLog ? "on" : "off");
        return;
    }
    std::string heater;  // the bench's goes to the mock one
    if (line == "heater on") heater = R"({"on":true,"thermostat":true})";
    else if (line == "heater on manual") heater = R"({"on":true,"thermostat":false})";
    else if (line == "heater off") heater = R"({"on":false})";
    else if (line == "heater mode thermo") heater = R"({"thermostat":true})";
    else if (line == "heater mode manual") heater = R"({"thermostat":false})";
    else if (sscanf(line.c_str(), "heater temp %d", &n) == 1) heater = R"({"temp":)" + std::to_string(n) + "}";
    else if (sscanf(line.c_str(), "heater gear %d", &n) == 1) heater = R"({"gear":)" + std::to_string(n) + "}";
    else return void(hub::console.println("unknown command; type help"));
    remote({"", "the console", heater, "", 0}, [](const hub::uplink::CommandResult&) {});  // the log says
}

}  // namespace

void setup() {
    hub::console.begin();
    const uint32_t start = millis();
    while (!Serial && millis() - start < 2000) delay(10);
#ifdef HUB_TEST_BAD_SERVER
    hub::console.printf("\nJuno Hub · ROLLBACK TEST BUILD · reset: %s · type help\n", resetReason());
#else
    hub::console.printf("\nJuno Hub · reset: %s · type help\n", resetReason());
#endif
    const esp_reset_reason_t why = esp_reset_reason();
    const bool powerCut = why == ESP_RST_POWERON || why == ESP_RST_BROWNOUT;
    const bool unplanned =
        why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
    hub::settings::begin();  // first: the "keep" switch
    // After a restart (not a power cut) the clock, history and log carry on from what was kept, unless
    // a guard says start fresh (keep.h; docs/HUB.md, "History").
    const int64_t lastBootS = hub::keep::begin(powerCut, unplanned);
    hub::log::begin(lastBootS);
    hub::log::info("hub: started, firmware %s, reset: %s", hub::messages::kFirmware, resetReason());
    hub::keep::logDecision();
    // After a crash or watchdog, the chip's crash report: logged (task crash decodes it) and named in the
    // crash notification (docs/HUB.md, "Seeing what happened").
    const std::string crash = hub::crashreport::begin(unplanned);
    hub::memwatch::begin(unplanned);  // the memory record; after a crash, the hours before it
    hub::ota::beginWatchdog();

    NimBLEDevice::init(HUB_HOSTNAME);
    // The most the chip has (its default is 9), for reach: broadcasts, scans and every connection.
    if (!NimBLEDevice::setPower(20)) hub::log::error("ble: transmit power not set");
    // Juno's in-van link, same command handler as the server's. Its GATT service has to be
    // registered before scanning starts (NimBLE asserts in ble_svc_gap_init otherwise).
    hub::ble::begin(remote);
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(&scanCallbacks, true);  // every advert, not just the first per device
    // Passive: never ask a device for a scan response. The fridge and propane sensors (and the others)
    // advertise as ADV_IND, and Bluetooth requires such a device to answer every scan request, so active
    // scanning cost each coin-cell sensor an extra transmission per broadcast, around the clock. The hub
    // finds the battery and heater by address; only their names (in scan responses) are lost.
    scan->setActiveScan(false);
    scan->setInterval(100);
    scan->setWindow(100);  // listen 100 % of the time (Shelly speaks once a minute)
    scan->setDuplicateFilter(false);
    // Only the van's devices, and the library keeps them: it never deletes an advert while a callback may
    // still be reading it. With "keep no list" (setMaxResults(0)), every stop deleted the adverts it held,
    // from the main loop, while the Bluetooth task could be inside onResult with one of them: the
    // 2026-12-21 crash (docs/HUB.md, "Seeing what happened"; reproduced with "scan cycles"). The radio's filter
    // drops everything else, so the list holds at most these six, and it's never cleared (restarts keep
    // it). Both address types for each: the filter matches type too. A new device: its address in secrets.h.
    // The filter has room for 12: these six, twice.
    for (const char* mac : kKnownMacs)
        for (uint8_t type : {BLE_ADDR_PUBLIC, BLE_ADDR_RANDOM})
            if (!NimBLEDevice::whiteListAdd(NimBLEAddress(std::string(mac), type)))
                hub::log::error("scan: no room in the filter for %s", mac);
    scan->setFilterPolicy(BLE_HCI_SCAN_FILT_USE_WL);
    scan->setMaxResults(0xFF);   // keep them (0xFF: no limit; the filter is the limit)
    scan->start(0, true, true);  // forever
    hub::console.printf("Scanning. Hub BLE address %s\n", NimBLEDevice::getAddress().toString().c_str());
    hub::net::begin();
    hub::sensors::begin();
    if (!hub::screen::begin()) hub::log::error("screen: off");
    hub::history::begin(lastBootS);
    hub::problems::begin(resetReason(), crash.c_str());
    hub::rooffan::begin();
#ifndef HUB_BENCH
    if (xTaskCreatePinnedToCoreWithCaps(devicesTask, "devices", kDevicesStack, nullptr, 1, &devicesHandle, 1,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        devicesHandle = nullptr;
        hub::log::error("battery and heater: their task couldn't start");
    }
    hub::usage::begin();
#endif
    hub::uplink::begin(resetReason(), remote, [](JsonObject h) {
        // Each van device's latest Bluetooth signal, so Juno can show reception at the hub.
        std::lock_guard<std::mutex> lock(mu);
        JsonObject rssi = h["rssi"].to<JsonObject>();
        for (const auto& d : devices.lines())
            if (d.count && !d.kind.empty()) rssi[d.kind] = d.rssi;
    });
#ifndef HUB_BENCH  // no Wi-Fi, so neither the server nor the dish
    hub::internet::begin();
#endif
    hub::ota::setHooks(
        [] {  // an update is starting: close the server's socket, and stop scanning so Wi-Fi gets the radio
            hub::internet::stop();
#ifndef HUB_BENCH
            stopDevices();
#endif
            hub::rooffan::stop();
            scanPaused = true;
            NimBLEDevice::getScan()->stop();
            hub::screen::stop();  // dark until the restart (see screen::stop)
        },
        [] {  // it failed: carry on as before (the screen needs a restart to come back)
            hub::log::error("firmware: update failed; restarting to bring the screen back");
            delay(200);
            ESP.restart();
            scanPaused = false;
            NimBLEDevice::getScan()->start(0, true, true);  // keep the list (see setup)
        });
}

void hub::gatt::pauseScan() {
    scanPaused = true;
    NimBLEDevice::getScan()->stop();
}

void hub::gatt::resumeScan() {
    if (devicesStop) return;  // an update has the radio
    scanPaused = false;
    NimBLEDevice::getScan()->start(0, true, true);  // keep the list (see setup)
}

namespace hub {
bool watching() { return modes.mode() == Mode::watching; }
}  // namespace hub

/// Watching or idle: who is looking. The devices' task does what that means for the battery and heater.
static void pollModes(hub::Millis now) {
    bool watcher = hub::uplink::live();
    watcher = watcher || hub::ble::watching() || hub::screen::isAwake();
    if (skipGrace && !watcher) {
        skipGrace = false;
        modes.endGrace();
    }
    modes.update(now, watcher);
    if (modes.changed()) {
        const bool w = modes.mode() == hub::Mode::watching;
        if (w) hub::log::info("mode: watching (%s), reading every 5 s", watchers().c_str());
        else hub::log::info("mode: idle (visiting every 5 min)");
    }
}

void loop() {
    static hub::Millis lastPrint = 0;
    static hub::LoopTimer timer(hub::longestWaits);
    const auto part = [](const char* name) { timer.part(name, hub::nowMs()); };
    const hub::Millis now = hub::nowMs();
    timer.pass(now);
    if (const auto line = hub::longestWaits.hourly(now)) hub::log::info("waits: %s", line->c_str());

    part("upkeep");
    hub::ota::feed();
    hub::memwatch::poll();
    hub::keep::poll();  // the kept clock each second; the fail-safe count clears after 5 min
    if (!devicesBusy()) {
        if (restartWanted) {
            hub::log::info("hub: restarting (console)");
            delay(200);
            ESP.restart();
        }
        part("update");
        hub::ota::poll();
    }
    part("console");
    hub::console.poll(handleCommand);
#ifndef HUB_BENCH  // the bench never joins Wi-Fi: mock data only, so no server link either
    scanTestPoll();
    part("wifi");
    hub::net::poll();
#endif
#ifndef HUB_BENCH  // the bench has mock Starlink data
    part("sign-in");
    hub::usage::poll();
#endif
    part("history");
    hub::history::poll();
    part("problems");
    hub::settings::poll();
    hub::problems::poll();
    part("server");
    hub::uplink::poll();
    part("sensors");
    hub::sensors::poll();
    part("phones");
    hub::ble::poll();
    part("commands");
    hub::commands::poll(remote);  // from the hub's own screen
    sendHeaterAnswers();
#ifdef HUB_BENCH
    hub::mock::poll();  // in place of the devices
#endif
    part("report");
    pollModes(now);
    if (now - lastPrint >= kPrintEvery) {
        lastPrint = now;
        printReport();
    }
    delay(20);
}
