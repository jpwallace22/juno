#include "velit.h"

namespace juno::velit {

std::vector<uint8_t> frame(Function fn, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> f = {0x55, uint8_t(11 + data.size()), 0, 0, 0, 1, 0, 0, 0, 0x2D, uint8_t(fn)};
    f.insert(f.end(), data.begin(), data.end());
    uint16_t sum = 0;
    for (uint8_t b : f) sum += b;
    f.push_back(uint8_t(sum >> 8));
    f.push_back(uint8_t(sum & 0xFF));
    return f;
}

std::optional<Reply> unwrap(const uint8_t* b, size_t n) {
    if (n < 16 || b[0] != 0xAA || b[10] != 0x53 || b[11] != 0x46) return std::nullopt;
    uint16_t sum = 0;
    for (size_t i = 0; i + 2 < n; i++) sum += b[i];
    if (sum != uint16_t(b[n - 2] << 8 | b[n - 1])) return std::nullopt;
    return Reply{b[12], std::vector<uint8_t>(b + 13, b + n - 2)};
}

std::optional<Status> parseStatus(const std::vector<uint8_t>& p) {
    if (p.size() < 7) return std::nullopt;
    Status s;
    s.fault = p[0];
    s.thermostatMode = p[1] == 2;
    s.gear = p[2];
    s.setTemp = p[3];
    s.fahrenheit = p[3] >= 40;  // it takes 4-37 °C or 40-99 °F
    s.machineState = p[4];
    return s;
}

std::optional<Sensors> parseSensors(const std::vector<uint8_t>& p, bool fahrenheit) {
    if (p.size() < 13) return std::nullopt;
    auto be = [&](size_t o) -> std::optional<int> {
        int v = p[o] << 8 | p[o + 1];
        if (v == 0xFFFF) return std::nullopt;
        return v;
    };
    Sensors s;
    s.fault = p[0];
    if (auto v = be(1)) s.supplyVolts = *v / 10.0;
    if (auto v = be(5)) s.roomTemp = fahrenheit ? *v - 60 : *v - 50;
    // Altitude is signed (metres; below sea level comes as e.g. 0xFFCF = -49). 0xFFFF stays "no reading",
    // so a true -1 m reads as none.
    if (auto v = be(11)) s.altitude = int16_t(uint16_t(*v));
    return s;
}

const char* stateName(int state) {
    switch (state) {
        case 0: return "Standby";
        case 1: return "Running";
        case 2: return "Cooling down";
        case 3: return "Overtemp standby";
        case 4: return "Cleaning";
        case 5: return "Clean complete";
        default: return "?";
    }
}

const char* faultName(int fault) {
    switch (fault) {
        case 1: return "Ignition failure";
        case 2: return "Flame out";
        case 3: return "Voltage";
        case 4: return "Heat exchanger temp";
        case 5: return "Ignition sensor";
        case 6: return "Outlet sensor";
        case 7: return "Fuel pump";
        case 8: return "Fan";
        case 9: return "Inlet sensor";
        case 10: return "Glow plug";
        case 11: return "Ambient temp";
        case 12: return "Altitude";
        case 13: return "Fan blockage";
        case 14: return "CO exceeded";
        case 15: return "LIN comm";
        default: return nullptr;
    }
}

}  // namespace juno::velit
