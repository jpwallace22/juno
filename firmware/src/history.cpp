#include "history.h"

#include <Arduino.h>

#include <mutex>

#include "clock.h"
#include "ring.h"
#include "state.h"
#include "uptime.h"

namespace hub::history {

namespace {
Ring<Sample> ring;
MinuteClock minute;
Day day24;
uint32_t dayV = 0;
std::mutex mu;
FridgeExtremes fridge24;  // recomputed with each new minute

std::string val(int16_t v, double scale, const char* fmt) {
    if (v == kUnknown) return "—";
    char buf[24];
    snprintf(buf, sizeof buf, fmt, v / scale);
    return buf;
}
}  // namespace

bool begin() {
    auto* storage = static_cast<Sample*>(ps_malloc(kHistoryCapacity * sizeof(Sample)));
    if (!storage) return false;
    ring.attach(storage, kHistoryCapacity);
    return true;
}

void poll() {
    const Millis now = nowMs();
    if (!minute.due(now)) return;
    Sample s;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        s = takeSample(state, now);
    }
    std::lock_guard<std::mutex> lock(mu);
    ring.push(s);
    auto at = [](size_t i, Sample& out) { return ring.at(i, out); };
    fridge24 = hub::fridgeExtremes(at, ring.count(), s.upMin);
    day24 = hub::dayOf(at, ring.count(), s.upMin);
    dayV++;
}

bool oldest(int32_t& upMin) {
    std::lock_guard<std::mutex> lock(mu);
    Sample s;
    if (!ring.at(ring.count() - 1, s)) return false;
    upMin = s.upMin;
    return true;
}

size_t restoreOlder(const Sample* older, size_t n) {
    auto* scratch = static_cast<Sample*>(ps_malloc(kHistoryCapacity * sizeof(Sample)));
    if (!scratch) return 0;
    std::lock_guard<std::mutex> lock(mu);
    const size_t added = hub::restoreOlder(ring, older, n, scratch);
    free(scratch);
    Sample newest;
    if (added && ring.at(0, newest)) {  // the lows and highs and sparklines include it now
        auto at = [](size_t i, Sample& out) { return ring.at(i, out); };
        fridge24 = hub::fridgeExtremes(at, ring.count(), newest.upMin);
        day24 = hub::dayOf(at, ring.count(), newest.upMin);
        dayV++;
    }
    return added;
}

uint32_t dayVersion() {
    std::lock_guard<std::mutex> lock(mu);
    return dayV;
}

Day day() {
    std::lock_guard<std::mutex> lock(mu);
    return day24;
}

FridgeExtremes fridgeExtremes() {
    std::lock_guard<std::mutex> lock(mu);
    return fridge24;
}

size_t count() {
    std::lock_guard<std::mutex> lock(mu);
    return ring.count();
}

bool at(size_t back, Sample& out) {
    std::lock_guard<std::mutex> lock(mu);
    return ring.at(back, out);
}

std::string describe(const Sample& s) {
    char t[24];
    clock::format(clock::epochForUptime(int64_t(s.upMin) * 60), t, sizeof t);
    std::string heater = s.heaterState == 0xFF ? "—"
                                               : std::string(juno::velit::stateName(s.heaterState)) +
                                                     ((s.heaterFlags & 1) ? "/thermo" : "/manual");
    std::string dish = s.dishState == 0xFF ? "off" : juno::starlink::stateName(juno::starlink::State(s.dishState));
    return std::string(t) + "  batt " + val(s.batterySoc, 1, "%.0f%%") + " " + val(s.batteryCentiV, 100, "%.2fV") +
           " " + val(s.batteryDeciA, 10, "%+.1fA") + "  solar " + val(s.solarW, 1, "%.0fW") + "  fridge " +
           val(s.fridgeDeciF, 10, "%.1f°F") + "  propane " + val(s.propaneMM, 1, "%.0fmm") + "  heater " + heater +
           " room " + val(s.heaterRoom, 1, "%.0f°") + "  dish " + dish + " " + val(s.dishLatencyMs, 1, "%.0fms") +
           "  CO2 " + val(s.co2Ppm, 1, "%.0f ppm");
}

}  // namespace hub::history
