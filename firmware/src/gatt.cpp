#include "gatt.h"

#include <Arduino.h>

#include "console.h"

namespace hub::gatt {

bool stepLog = false;
std::recursive_mutex radio;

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

bool same(const std::optional<juno::velit::Status>& a, const std::optional<juno::velit::Status>& b) {
    return a && b && a->fault == b->fault && a->thermostatMode == b->thermostatMode && a->gear == b->gear &&
           a->setTemp == b->setTemp && a->machineState == b->machineState;
}
}  // namespace

Link::Link(Kind kind) : kind_(kind), replied_(xSemaphoreCreateBinary()) {}

Link::~Link() {
    close();
    vSemaphoreDelete(replied_);
}

bool Link::isOpen() const { return client_ && client_->isConnected(); }

void Link::close() {
    if (client_) {
        std::lock_guard<std::recursive_mutex> lock(radio);
        STEP("disconnect");
        client_->disconnect();
        NimBLEDevice::deleteClient(client_);
        STEP("closed");
    }
    client_ = nullptr;
    write_ = nullptr;
}

bool Link::open(const NimBLEAddress& addr, std::string& why) {
    std::lock_guard<std::recursive_mutex> lock(radio);
    close();
    STEP("connect %s", addr.toString().c_str());
    client_ = NimBLEDevice::createClient();
    if (!client_) return why = "no free connection", false;
    client_->setConnectTimeout(kConnectTimeoutMs);
    if (!client_->connect(addr)) {
        why = "no connection (in use, or out of range)";
        close();
        return false;
    }
    STEP("connected, discovering");
    NimBLERemoteService* s = client_->getService(kService);
    NimBLERemoteCharacteristic* n = s ? s->getCharacteristic(kNotify) : nullptr;
    write_ = s ? s->getCharacteristic(kWrite) : nullptr;
    if (!n || !write_) {
        why = "service FFE0 not found";
        close();
        return false;
    }
    if (!n->subscribe(true, [this](NimBLERemoteCharacteristic*, uint8_t* d, size_t len, bool) { onNotify(d, len); })) {
        why = "subscribe failed";
        close();
        return false;
    }
    STEP("subscribed");
    return true;
}

void Link::onNotify(uint8_t* data, size_t len) {
    if (kind_ == Kind::battery) {
        std::vector<uint8_t> frame;
        std::lock_guard<std::mutex> lock(mu_);
        if (assembler_.append(data, len, frame)) {
            battery_ = juno::redodo::parse(frame);
            xSemaphoreGive(replied_);
        }
        return;
    }
    auto r = juno::velit::unwrap(data, len);
    if (!r) return;
    if (r->function == uint8_t(juno::velit::Function::status) && r->payload.size() >= 5)
        STEP("notify fn %02X: mode %d gear %d set %d state %d", r->function, r->payload[1], r->payload[2],
             r->payload[3], r->payload[4]);
    else
        STEP("notify fn %02X (%u bytes)", r->function, unsigned(r->payload.size()));
    std::lock_guard<std::mutex> lock(mu_);
    if (r->function == uint8_t(juno::velit::Function::status)) heater_ = juno::velit::parseStatus(r->payload);
    else if (r->function == uint8_t(juno::velit::Function::sensors)) heaterSensors_ = r->payload;
    else return;
    xSemaphoreGive(replied_);
}

bool Link::waitReply() {
    const bool ok = xSemaphoreTake(replied_, pdMS_TO_TICKS(kReplyTimeoutMs)) == pdTRUE;
    STEP("reply %s", ok ? "received" : "timed out");
    return ok;
}

/// Writes one heater frame and waits for its reply (status and sensor queries answer; commands may not).
bool Link::heaterWrite(const std::vector<uint8_t>& frame, bool expectReply) {
    xSemaphoreTake(replied_, 0);
    STEP("write %u bytes", unsigned(frame.size()));
    if (!write_ || !write_->writeValue(frame.data(), frame.size(), true)) return false;
    const bool ok = !expectReply || waitReply();
    delay(kHeaterWriteSpacingMs);
    return ok;
}

std::optional<juno::velit::Status> Link::heaterNow() {
    std::lock_guard<std::mutex> lock(mu_);
    return heater_;
}

std::string Link::describeHeater() {
    std::lock_guard<std::mutex> lock(mu_);
    if (!heater_) return "no status reply";
    const auto& s = *heater_;
    const char unit = s.fahrenheit ? 'F' : 'C';
    char buf[160];
    int n = snprintf(buf, sizeof buf, "%s  %s  set %d°%c  gear %d  fault %d", juno::velit::stateName(s.machineState),
                     s.thermostatMode ? "thermostat" : "manual", s.setTemp, unit, s.gear, s.fault);
    if (heaterSensors_) {
        if (auto se = juno::velit::parseSensors(*heaterSensors_, s.fahrenheit)) {
            snprintf(buf + n, sizeof buf - n, "  room %d°%c  %.1f V  alt %d", se->roomTemp.value_or(-99), unit,
                     se->supplyVolts.value_or(NAN), se->altitude.value_or(-1));
        }
    }
    return buf;
}

void Link::fillHeater(Visit& v) {
    std::lock_guard<std::mutex> lock(mu_);
    v.ok = heater_.has_value();
    v.heater = heater_;
    if (heater_ && heaterSensors_) v.heaterSensors = juno::velit::parseSensors(*heaterSensors_, heater_->fahrenheit);
}

Visit Link::read() {
    Visit v;
    const uint32_t start = millis();
    if (!isOpen()) return v.text = "not connected", v;

    if (kind_ == Kind::battery) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            assembler_ = {};
            battery_.reset();
        }
        xSemaphoreTake(replied_, 0);
        STEP("poll");
        write_->writeValue(juno::redodo::kPollCommand, sizeof juno::redodo::kPollCommand, false);
        const bool got = waitReply();
        v.ms = millis() - start;
        std::lock_guard<std::mutex> lock(mu_);
        if (!got || !battery_) return v.text = "no reply", v;
        const auto& r = *battery_;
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

    {
        std::lock_guard<std::mutex> lock(mu_);
        heater_.reset();
        heaterSensors_.reset();
    }
    heaterWrite(juno::velit::statusQuery(), true);
    heaterWrite(juno::velit::sensorQuery(), true);
    v.ms = millis() - start;
    v.text = describeHeater();
    fillHeater(v);
    return v;
}

Visit Link::command(const std::vector<uint8_t>& frame) {
    Visit v;
    const uint32_t start = millis();
    if (!isOpen()) return v.text = "not connected", v;
    heaterWrite(juno::velit::statusQuery(), true);
    const auto before = heaterNow();
    if (!heaterWrite(frame, false)) return v.text = "write failed", v.ms = millis() - start, v;
    // The heater applies a command a few seconds later; poll until its status changes, unless it
    // already shows what the command asks for (e.g. setting the temperature it's already at).
    int waited = 0;
    bool changed = false;
    const bool already = before && alreadyDone(*before, frame);
    while (!already && waited < kHeaterChangeWaitS && !changed) {
        delay(1000);
        waited++;
        heaterWrite(juno::velit::statusQuery(), true);
        changed = !same(before, heaterNow());
    }
    v.ms = millis() - start;
    v.text = describeHeater() + (already  ? "  (already set)"
                                 : changed ? "  (changed after " + std::to_string(waited) + " s)"
                                           : "  (no change seen)");
    fillHeater(v);
    return v;
}

// ---- One-off visits

namespace {
Visit visit(Kind kind, const NimBLEAddress& addr, const std::vector<uint8_t>* frame) {
    Link l(kind);
    Visit v;
    const uint32_t start = millis();
    if (!l.open(addr, v.text)) return v.ms = millis() - start, v;
    v = frame ? l.command(*frame) : l.read();
    l.close();
    v.ms = millis() - start;
    return v;
}
}  // namespace

Visit battery(const NimBLEAddress& addr) { return visit(Kind::battery, addr, nullptr); }
Visit heater(const NimBLEAddress& addr) { return visit(Kind::heater, addr, nullptr); }
Visit heaterCommand(const NimBLEAddress& addr, const std::vector<uint8_t>& frame) {
    return visit(Kind::heater, addr, &frame);
}

}  // namespace hub::gatt
