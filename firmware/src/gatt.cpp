#include "gatt.h"

#include <Arduino.h>

#include <mutex>
#include <optional>

#include "console.h"
#include "redodo.h"
#include "velit.h"

namespace hub::gatt {

bool stepLog = false;

namespace {

const NimBLEUUID kService("FFE0"), kNotify("FFE1"), kWrite("FFE2");
constexpr uint32_t kConnectTimeoutMs = 5000;
constexpr uint32_t kReplyTimeoutMs = 3000;
constexpr uint32_t kHeaterWriteSpacingMs = 500;  // same as Juno
// The heater reports a command's effect a few seconds later; wait up to this long for it.
constexpr int kHeaterChangeWaitS = 8;

// Step log for each visit, so a stall shows where it happened.
#define STEP(...) \
    if (stepLog) hub::console.printf("  gatt: " __VA_ARGS__), hub::console.println()

// Notifications arrive on the NimBLE host task; visits wait on this semaphore (created on first use).
SemaphoreHandle_t replied = nullptr;
std::mutex mu;
juno::redodo::FrameAssembler assembler;
std::optional<juno::redodo::Reading> batteryReading;
std::optional<juno::velit::Status> heaterStatus;
std::optional<std::vector<uint8_t>> heaterSensorsPayload;

struct Link {
    NimBLEClient* client = nullptr;
    NimBLERemoteCharacteristic* write = nullptr;
};

void close(Link& l) {
    if (l.client) {
        STEP("disconnect");
        l.client->disconnect();
        NimBLEDevice::deleteClient(l.client);
        STEP("closed");
    }
    l = {};
}

/// Connects, finds FFE0/FFE1/FFE2 and subscribes. On failure, fills `why`.
bool open(const NimBLEAddress& addr, NimBLERemoteCharacteristic::notify_callback onNotify, Link& l,
          std::string& why) {
    if (!replied) replied = xSemaphoreCreateBinary();
    STEP("connect %s", addr.toString().c_str());
    l.client = NimBLEDevice::createClient();
    l.client->setConnectTimeout(kConnectTimeoutMs);
    if (!l.client->connect(addr)) {
        why = "no connection (in use, or out of range)";
        close(l);
        return false;
    }
    STEP("connected, discovering");
    NimBLERemoteService* s = l.client->getService(kService);
    NimBLERemoteCharacteristic* n = s ? s->getCharacteristic(kNotify) : nullptr;
    l.write = s ? s->getCharacteristic(kWrite) : nullptr;
    if (!n || !l.write) {
        why = "service FFE0 not found";
        close(l);
        return false;
    }
    if (!n->subscribe(true, onNotify)) {
        why = "subscribe failed";
        close(l);
        return false;
    }
    STEP("subscribed");
    return true;
}

bool waitReply() {
    bool ok = xSemaphoreTake(replied, pdMS_TO_TICKS(kReplyTimeoutMs)) == pdTRUE;
    STEP("reply %s", ok ? "received" : "timed out");
    return ok;
}

void onBattery(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
    std::vector<uint8_t> frame;
    std::lock_guard<std::mutex> lock(mu);
    if (assembler.append(data, len, frame)) {
        batteryReading = juno::redodo::parse(frame);
        xSemaphoreGive(replied);
    }
}

void onHeater(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
    auto r = juno::velit::unwrap(data, len);
    if (!r) return;
    if (r->function == uint8_t(juno::velit::Function::status) && r->payload.size() >= 5)
        STEP("notify fn %02X: mode %d gear %d set %d state %d", r->function, r->payload[1], r->payload[2],
             r->payload[3], r->payload[4]);
    else
        STEP("notify fn %02X (%u bytes)", r->function, unsigned(r->payload.size()));
    std::lock_guard<std::mutex> lock(mu);
    if (r->function == uint8_t(juno::velit::Function::status)) heaterStatus = juno::velit::parseStatus(r->payload);
    else if (r->function == uint8_t(juno::velit::Function::sensors)) heaterSensorsPayload = r->payload;
    else return;
    xSemaphoreGive(replied);
}

std::string describeHeater() {
    std::lock_guard<std::mutex> lock(mu);
    if (!heaterStatus) return "no status reply";
    const auto& s = *heaterStatus;
    const char unit = s.fahrenheit ? 'F' : 'C';
    char buf[160];
    int n = snprintf(buf, sizeof buf, "%s  %s  set %d°%c  gear %d  fault %d", juno::velit::stateName(s.machineState),
                     s.thermostatMode ? "thermostat" : "manual", s.setTemp, unit, s.gear, s.fault);
    if (heaterSensorsPayload) {
        if (auto se = juno::velit::parseSensors(*heaterSensorsPayload, s.fahrenheit)) {
            snprintf(buf + n, sizeof buf - n, "  room %d°%c  %.1f V  alt %d", se->roomTemp.value_or(-99), unit,
                     se->supplyVolts.value_or(NAN), se->altitude.value_or(-1));
        }
    }
    return buf;
}

/// Writes one heater frame and waits for its reply (status and sensor queries answer; commands may not).
bool heaterWrite(Link& l, const std::vector<uint8_t>& frame, bool expectReply) {
    xSemaphoreTake(replied, 0);
    STEP("write %u bytes", unsigned(frame.size()));
    if (!l.write->writeValue(frame.data(), frame.size(), true)) return false;
    bool ok = !expectReply || waitReply();
    delay(kHeaterWriteSpacingMs);
    return ok;
}

/// Whether the heater's status already shows what this command frame asks for.
/// Frame: 55 LEN 00000001 0000002D FUNC DATA CHK16, so FUNC is byte 10 and DATA byte 11.
bool alreadyDone(const juno::velit::Status& s, const std::vector<uint8_t>& frame) {
    if (frame.size() < 14) return false;
    using Fn = juno::velit::Function;
    const uint8_t data = frame[11];
    switch (Fn(frame[10])) {
        case Fn::setTemp: return s.setTemp == data;
        case Fn::setGear: return s.gear == data;
        case Fn::setMode: return s.thermostatMode == (data == 2);
        case Fn::startup: return s.isOn();
        case Fn::shutdown: return !s.isOn();
        default: return false;
    }
}
}  // namespace

Visit battery(const NimBLEAddress& addr) {
    Visit v;
    const uint32_t start = millis();
    {
        std::lock_guard<std::mutex> lock(mu);
        assembler = {};
        batteryReading.reset();
    }
    Link l;
    if (!open(addr, onBattery, l, v.text)) return v.ms = millis() - start, v;
    xSemaphoreTake(replied, 0);
    STEP("poll");
    l.write->writeValue(juno::redodo::kPollCommand, sizeof juno::redodo::kPollCommand, false);
    const bool got = waitReply();
    close(l);
    v.ms = millis() - start;

    std::lock_guard<std::mutex> lock(mu);
    if (!got || !batteryReading) return v.text = "no reply", v;
    const auto& r = *batteryReading;
    int lo = 99999, hi = 0;
    for (int mv : r.cellMillivolts) lo = std::min(lo, mv), hi = std::max(hi, mv);
    char buf[160];
    snprintf(buf, sizeof buf, "%d %%  %.2f V  %+.2f A  %+.0f W  %.1f/%d Ah  cells Δ%d mV  %d °C  %d cycles",
             r.socPercent, r.volts, r.amps, r.volts * r.amps, r.remainingAh, r.capacityAh,
             r.cellMillivolts.empty() ? 0 : hi - lo, r.cellTempC, r.cycles);
    v.ok = true;
    v.text = buf;
    v.battery = r;
    return v;
}

Visit heater(const NimBLEAddress& addr) {
    Visit v;
    const uint32_t start = millis();
    {
        std::lock_guard<std::mutex> lock(mu);
        heaterStatus.reset();
        heaterSensorsPayload.reset();
    }
    Link l;
    if (!open(addr, onHeater, l, v.text)) return v.ms = millis() - start, v;
    heaterWrite(l, juno::velit::statusQuery(), true);
    heaterWrite(l, juno::velit::sensorQuery(), true);
    close(l);
    v.ms = millis() - start;
    v.text = describeHeater();
    std::lock_guard<std::mutex> lock(mu);
    v.ok = heaterStatus.has_value();
    v.heater = heaterStatus;
    if (heaterStatus && heaterSensorsPayload)
        v.heaterSensors = juno::velit::parseSensors(*heaterSensorsPayload, heaterStatus->fahrenheit);
    return v;
}

Visit heaterCommand(const NimBLEAddress& addr, const std::vector<uint8_t>& frame) {
    Visit v;
    const uint32_t start = millis();
    auto snapshot = [] {
        std::lock_guard<std::mutex> lock(mu);
        return heaterStatus;
    };
    auto same = [](const std::optional<juno::velit::Status>& a, const std::optional<juno::velit::Status>& b) {
        return a && b && a->fault == b->fault && a->thermostatMode == b->thermostatMode && a->gear == b->gear &&
               a->setTemp == b->setTemp && a->machineState == b->machineState;
    };
    {
        std::lock_guard<std::mutex> lock(mu);
        heaterStatus.reset();
        heaterSensorsPayload.reset();
    }
    Link l;
    if (!open(addr, onHeater, l, v.text)) return v.ms = millis() - start, v;
    heaterWrite(l, juno::velit::statusQuery(), true);
    const auto before = snapshot();
    if (!heaterWrite(l, frame, false)) {
        close(l);
        v.text = "write failed";
        return v.ms = millis() - start, v;
    }
    // The heater applies a command a few seconds later; poll until its status changes, unless it
    // already shows what the command asks for (e.g. setting the temperature it's already at).
    int waited = 0;
    bool changed = false;
    const bool already = before && alreadyDone(*before, frame);
    while (!already && waited < kHeaterChangeWaitS && !changed) {
        delay(1000);
        waited++;
        heaterWrite(l, juno::velit::statusQuery(), true);
        changed = !same(before, snapshot());
    }
    close(l);
    v.ms = millis() - start;
    v.text = describeHeater() + (already  ? "  (already set)"
                                 : changed ? "  (changed after " + std::to_string(waited) + " s)"
                                           : "  (no change seen)");
    std::lock_guard<std::mutex> lock(mu);
    v.ok = heaterStatus.has_value();
    v.heater = heaterStatus;
    if (heaterStatus && heaterSensorsPayload)
        v.heaterSensors = juno::velit::parseSensors(*heaterSensorsPayload, heaterStatus->fahrenheit);
    return v;
}

}  // namespace hub::gatt
