#pragma once
#include <string>
#include <vector>

#include "core_time.h"

/// The report's one line per van device. Slots are created up front for the van's own addresses and
/// nothing else is ever added, so it can't grow no matter how many other devices are around.
namespace hub {

struct DeviceLine {
    std::string mac, kind, name, text;
    int rssi = 0;
    long rssiSum = 0;
    uint32_t count = 0;
    Millis heardAt = 0;
};

class DeviceTable {
public:
    explicit DeviceTable(const std::vector<std::string>& macs);

    /// Returns false (and stores nothing) for an address that isn't one of the van's.
    bool record(const std::string& mac, const char* kind, const std::string& name, const std::string& text, int rssi,
                Millis now);
    bool setText(const std::string& mac, const std::string& text);
    bool isOurs(const std::string& mac) const;
    const std::vector<DeviceLine>& lines() const { return lines_; }

private:
    DeviceLine* find(const std::string& mac);
    std::vector<DeviceLine> lines_;
};

}  // namespace hub
