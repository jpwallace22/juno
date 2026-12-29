#pragma once
#include <NimBLEDevice.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "redodo.h"
#include "velit.h"

/// Battery and heater over GATT (docs/HUB.md, "Watching and idle"). A `Link` is one device's
/// connection: opened and kept while someone is watching (read every 5 s, commands on the open link),
/// or opened for one visit and closed. Blocking; use each Link from one task only. The caller pauses
/// scanning while a link is being opened.
namespace hub::gatt {

/// Print each connect/discover/write/reply step (console: "log gatt on|off").
extern bool stepLog;

/// The scan, stopped while a connection is made (main.cpp). Call within a radio::Turn.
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

    /// Connects, finds FFE0/FFE1/FFE2 and subscribes. Call within a radio::Turn. On failure, fills `why`.
    bool open(const NimBLEAddress& addr, std::string& why);
    void close();
    bool isOpen() const;

    Visit read();                                  // battery: poll; heater: status and sensors
    Visit status();                                // heater: that alone
    bool send(const std::vector<uint8_t>& frame);  // heater: as given. False: it couldn't be written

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
    std::string describeHeater();
    void fillHeater(Visit& v);
};

}  // namespace hub::gatt
