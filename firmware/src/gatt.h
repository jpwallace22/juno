#pragma once
#include <NimBLEDevice.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "redodo.h"
#include "velit.h"

/// Battery and heater over GATT (docs/HUB.md §5.3, HUB-FIRST.md §2). A `Link` is one device's
/// connection: opened and kept while someone is watching (read every 5 s, commands on the open link),
/// or opened for one visit and closed. Blocking; use each Link from one task only. The caller pauses
/// scanning while a link is being opened.
namespace hub::gatt {

/// Print each connect/discover/write/reply step (console: "log gatt on|off").
extern bool stepLog;

/// Held while connecting, disconnecting or stopping the scan: the main loop (battery, heater) and the fan's
/// task take turns with the radio.
extern std::recursive_mutex radio;
/// The scan, stopped while a connection is made (main.cpp). Call with `radio` held.
void pauseScan();
void resumeScan();

struct Visit {
    bool ok = false;
    std::string text;  // one-line summary, or why it failed
    uint32_t ms = 0;   // how long it took
    std::optional<juno::redodo::Reading> battery;
    std::optional<juno::velit::Status> heater;
    std::optional<juno::velit::Sensors> heaterSensors;
};

enum class Kind { battery, heater };

class Link {
public:
    explicit Link(Kind kind);
    ~Link();
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    /// Connects, finds FFE0/FFE1/FFE2 and subscribes. On failure, fills `why`.
    bool open(const NimBLEAddress& addr, std::string& why);
    void close();
    bool isOpen() const;

    Visit read();                                       // battery: poll; heater: status and sensors
    Visit command(const std::vector<uint8_t>& frame);   // heater: send as given, read back until it shows

private:
    Kind kind_;
    NimBLEClient* client_ = nullptr;
    NimBLERemoteCharacteristic* write_ = nullptr;
    SemaphoreHandle_t replied_ = nullptr;  // given by notifications (NimBLE task), taken here
    std::mutex mu_;
    juno::redodo::FrameAssembler assembler_;
    std::optional<juno::redodo::Reading> battery_;
    std::optional<juno::velit::Status> heater_;
    std::optional<std::vector<uint8_t>> heaterSensors_;

    void onNotify(uint8_t* data, size_t len);
    bool waitReply();
    bool heaterWrite(const std::vector<uint8_t>& frame, bool expectReply);
    std::optional<juno::velit::Status> heaterNow();
    std::string describeHeater();
    void fillHeater(Visit& v);
};

/// One-off visits: open, do it, close.
Visit battery(const NimBLEAddress& addr);
Visit heater(const NimBLEAddress& addr);
Visit heaterCommand(const NimBLEAddress& addr, const std::vector<uint8_t>& frame);

}  // namespace hub::gatt
