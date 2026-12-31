#include "sample_row.h"

namespace hub {

namespace {
void put(JsonArray row, int16_t v) {
    if (v == kUnknown) row.add(nullptr);
    else row.add(v);
}
void putByte(JsonArray row, uint8_t v) {
    if (v == 0xFF) row.add(nullptr);
    else row.add(v);
}
// A value past the end of an older row reads as null too.
int16_t get(JsonVariantConst v) { return v.isNull() ? kUnknown : int16_t(v.as<int>()); }
uint8_t getByte(JsonVariantConst v) { return v.isNull() ? 0xFF : uint8_t(v.as<int>()); }
}  // namespace

void writeRow(JsonArray r, const Sample& s, uint32_t minute) {
    r.add(minute);
    put(r, s.batterySoc), put(r, s.batteryCentiV), put(r, s.batteryDeciA);
    put(r, s.solarW), put(r, s.solarYieldDaWh), put(r, s.fridgeDeciF), put(r, s.propaneMM), put(r, s.heaterRoom);
    putByte(r, s.heaterState), putByte(r, s.heaterFlags), putByte(r, s.dishState);
    put(r, s.dishLatencyMs);
    put(r, s.co2Ppm);                           // 13: rows from before the CO2 sensor end at 12
    put(r, s.fanSpeed), putByte(r, s.fanMode);  // 14, 15: from before the fan, at 13
    const auto used = usedW(s);                 // 16: worked out from the row, so it isn't read back
    put(r, used ? int16_t(*used) : kUnknown);
    putByte(r, s.chargerState), put(r, s.dishDeciW), put(r, s.fanDeciW);  // 17 to 19
}

std::optional<Sample> readRow(JsonArrayConst r, int64_t bootMinute) {
    if (r.size() < 13) return std::nullopt;
    Sample s;
    s.upMin = int32_t(int64_t(r[0].as<uint32_t>()) - bootMinute);
    s.batterySoc = get(r[1]), s.batteryCentiV = get(r[2]), s.batteryDeciA = get(r[3]);
    s.solarW = get(r[4]), s.solarYieldDaWh = get(r[5]), s.fridgeDeciF = get(r[6]);
    s.propaneMM = get(r[7]), s.heaterRoom = get(r[8]);
    s.heaterState = getByte(r[9]), s.heaterFlags = getByte(r[10]), s.dishState = getByte(r[11]);
    s.dishLatencyMs = get(r[12]);
    s.co2Ppm = get(r[13]);
    s.fanSpeed = get(r[14]), s.fanMode = getByte(r[15]);
    s.chargerState = getByte(r[17]), s.dishDeciW = get(r[18]), s.fanDeciW = get(r[19]);
    return s;
}

}  // namespace hub
