#include "bthome.h"

namespace juno::bthome {

namespace {
/// Value size in bytes for a BTHome v2 object ID, or -1 if unknown.
int objectSize(uint8_t id) {
    switch (id) {
        case 0x00:
        case 0x01:
        case 0x09:
        case 0x2E:
        case 0x2F:
        case 0x3A:
        case 0x46:
        case 0x57:
        case 0x58:
        case 0x59:
        case 0x60: return 1;
        case 0x02:
        case 0x03:
        case 0x06:
        case 0x07:
        case 0x08:
        case 0x0C:
        case 0x0D:
        case 0x0E:
        case 0x12:
        case 0x13:
        case 0x14:
        case 0x3C:
        case 0x3D:
        case 0x3F:
        case 0x40:
        case 0x41:
        case 0x43:
        case 0x44:
        case 0x45:
        case 0x47:
        case 0x48:
        case 0x49:
        case 0x4A:
        case 0x51:
        case 0x52:
        case 0x56:
        case 0x5A:
        case 0x5D:
        case 0x5E:
        case 0x5F:
        case 0x61:
        case 0xF0: return 2;
        case 0x04:
        case 0x05:
        case 0x0A:
        case 0x0B:
        case 0x42:
        case 0x4B:
        case 0xF2: return 3;
        case 0x3E:
        case 0x4C:
        case 0x4D:
        case 0x4E:
        case 0x4F:
        case 0x50:
        case 0x55:
        case 0x5B:
        case 0x5C:
        case 0xF1: return 4;
        default:
            if (id >= 0x0F && id <= 0x2D) return 1;  // binary sensors
            return -1;
    }
}

uint16_t u16(const uint8_t* v) { return uint16_t(v[0] | v[1] << 8); }
}  // namespace

Result decode(const uint8_t* d, size_t n) {
    Result r;
    if (n < 1) return r.error = Error::tooShort, r;
    uint8_t info = d[0];
    if (info >> 5 != 2) return r.error = Error::unsupportedVersion, r;
    if (info & 0x01) return r.error = Error::encrypted, r;

    Reading& o = r.reading;
    size_t i = 1;
    while (i < n) {
        uint8_t id = d[i++];
        int size;
        if (id == 0x53 || id == 0x54) {  // text / raw: length-prefixed
            if (i >= n) break;
            size = 1 + d[i];
        } else {
            size = objectSize(id);
            if (size < 0) break;
        }
        if (i + size > n) break;
        const uint8_t* v = d + i;
        i += size;
        switch (id) {
            case 0x00: o.packetID = v[0]; break;
            case 0x01: o.batteryPercent = v[0]; break;
            case 0x02: o.temperatureC = int16_t(u16(v)) * 0.01; break;
            case 0x03: o.humidityPercent = u16(v) * 0.01; break;
            case 0x2E: o.humidityPercent = double(v[0]); break;
            case 0x3A: o.buttonPressed = v[0] != 0; break;
            case 0x45: o.temperatureC = int16_t(u16(v)) * 0.1; break;
            case 0x57: o.temperatureC = double(int8_t(v[0])); break;
            default: break;
        }
    }
    return r;
}

}  // namespace juno::bthome
