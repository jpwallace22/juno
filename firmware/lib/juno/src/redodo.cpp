#include "redodo.h"

namespace juno::redodo {

bool FrameAssembler::append(const uint8_t* chunk, size_t n, std::vector<uint8_t>& frame) {
    buf_.insert(buf_.end(), chunk, chunk + n);
    if (buf_.size() >= 2 && (buf_[0] != 0 || buf_[1] != 0)) {
        buf_.clear();
        return false;
    }
    if (buf_.size() < 4) return false;
    size_t total = size_t(buf_[2]) + 4;
    if (buf_.size() < total) return false;
    frame.assign(buf_.begin(), buf_.begin() + total);
    buf_.clear();
    uint8_t sum = 0;
    for (size_t i = 0; i + 1 < frame.size(); i++) sum += frame[i];
    return sum == frame.back();
}

std::optional<Reading> parse(const std::vector<uint8_t>& f) {
    if (f.size() < 100) return std::nullopt;
    auto u16 = [&](size_t o) { return int(f[o] | f[o + 1] << 8); };
    auto i16 = [&](size_t o) { return int(int16_t(uint16_t(u16(o)))); };
    auto u32 = [&](size_t o) { return uint32_t(u16(o)) | uint32_t(u16(o + 2)) << 16; };
    Reading r;
    r.volts = u16(12) / 1000.0;
    r.amps = int32_t(u32(48)) / 1000.0;
    r.socPercent = u16(90);
    r.remainingAh = u16(62) / 100.0;
    r.capacityAh = int(u32(64) / 100);
    for (int i = 0; i < 16; i++) {
        int mv = u16(16 + 2 * i);
        if (mv != 0) r.cellMillivolts.push_back(mv);
    }
    r.cellTempC = i16(52);
    r.mosfetTempC = i16(54);
    r.cycles = int(u32(96));
    r.healthPercent = int(u32(92));
    r.faultFlags = u32(76);
    return r;
}

}  // namespace juno::redodo
