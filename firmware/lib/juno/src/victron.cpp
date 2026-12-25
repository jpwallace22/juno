#include "victron.h"

#include <vector>

#include "aes.h"

namespace juno::victron {

namespace {
/// LSB-first bit reader for Victron's bit-packed records.
struct BitReader {
    const uint8_t* bytes{};
    size_t count{};
    size_t pos = 0;

    uint32_t unsignedBits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; i++) {
            size_t byte = pos / 8, bit = pos % 8;
            if (byte < count && ((bytes[byte] >> bit) & 1)) v |= 1u << i;
            pos++;
        }
        return v;
    }

    int32_t signedBits(int n) {
        uint32_t v = unsignedBits(n);
        return (v & (1u << (n - 1))) ? int32_t(int64_t(v) - (int64_t(1) << n)) : int32_t(v);
    }
};

Solar parseSolar(const uint8_t* p, size_t n) {
    BitReader r{p, n};
    Solar s;
    uint32_t cs = r.unsignedBits(8), er = r.unsignedBits(8);
    if (cs != 0xFF) s.chargeState = int(cs);
    if (er != 0xFF) s.error = int(er);
    int32_t v = r.signedBits(16);
    if (v != 0x7FFF) s.volts = v / 100.0;
    int32_t a = r.signedBits(16);
    if (a != 0x7FFF) s.amps = a / 10.0;
    uint32_t y = r.unsignedBits(16);
    if (y != 0xFFFF) s.yieldWh = int(y) * 10;
    uint32_t w = r.unsignedBits(16);
    if (w != 0xFFFF) s.pvW = int(w);
    uint32_t l = r.unsignedBits(9);
    if (l != 0x1FF) s.loadAmps = l / 10.0;
    return s;
}
}  // namespace

bool aesCtr(const uint8_t* in, size_t n, uint8_t* out, const uint8_t key[16], uint16_t iv) {
    uint8_t counter[16] = {uint8_t(iv & 0xFF), uint8_t(iv >> 8)};
    uint8_t ks[16];
    for (size_t off = 0; off < n; off += 16) {
        if (!aes128EncryptBlock(key, counter, ks)) return false;
        for (size_t i = 0; i < 16 && off + i < n; i++) out[off + i] = in[off + i] ^ ks[i];
        for (int i = 0; i < 16; i++)
            if (++counter[i] != 0) break;
    }
    return true;
}

Result decode(const uint8_t* p, size_t n, const uint8_t key[16]) {
    Result r;
    if (n < 9 || p[0] != 0x10) return r.error = Error::notInstantReadout, r;
    if (p[7] != key[0]) return r.error = Error::keyMismatch, r;
    r.model = uint16_t(p[2] | p[3] << 8);
    if (p[4] != 0x01) return r.error = Error::notSolar, r;
    uint16_t iv = uint16_t(p[5] | p[6] << 8);
    std::vector<uint8_t> plain(n - 8);
    if (!aesCtr(p + 8, n - 8, plain.data(), key, iv)) return r.error = Error::crypto, r;
    r.solar = parseSolar(plain.data(), plain.size());
    return r;
}

const char* chargeStateName(int s) {
    switch (s) {
        case 0: return "Off";
        case 2: return "Fault";
        case 3: return "Bulk";
        case 4: return "Absorption";
        case 5: return "Float";
        case 6: return "Storage";
        case 7: return "Equalize";
        case 245: return "Starting";
        case 246: return "Repeated absorption";
        case 247: return "Recondition";
        case 248: return "BatterySafe";
        case 252: return "External control";
        default: return "?";
    }
}

}  // namespace juno::victron
