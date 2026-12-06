#include "device_table.h"

namespace hub {

namespace {
constexpr size_t kMaxText = 200;  // keeps each line's strings bounded too
}

DeviceTable::DeviceTable(const std::vector<std::string>& macs) {
    lines_.reserve(macs.size());
    for (const auto& m : macs) {
        DeviceLine l;
        l.mac = m;
        l.kind.reserve(16);
        l.name.reserve(32);
        l.text.reserve(kMaxText);
        lines_.push_back(std::move(l));
    }
}

DeviceLine* DeviceTable::find(const std::string& mac) {
    for (auto& l : lines_)
        if (l.mac == mac) return &l;
    return nullptr;
}

bool DeviceTable::isOurs(const std::string& mac) const {
    for (const auto& l : lines_)
        if (l.mac == mac) return true;
    return false;
}

bool DeviceTable::record(const std::string& mac, const char* kind, const std::string& name, const std::string& text,
                         int rssi, Millis now) {
    DeviceLine* l = find(mac);
    if (!l) return false;
    l->kind.assign(kind);
    if (!name.empty()) l->name.assign(name, 0, 31);
    if (!text.empty()) l->text.assign(text, 0, kMaxText);
    l->rssi = rssi;
    l->rssiSum += rssi;
    l->count++;
    l->heardAt = now;
    return true;
}

bool DeviceTable::setText(const std::string& mac, const std::string& text) {
    DeviceLine* l = find(mac);
    if (!l) return false;
    l->text.assign(text, 0, kMaxText);
    return true;
}

}  // namespace hub
