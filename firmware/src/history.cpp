#include "history.h"

#include <Arduino.h>
#include <esp_attr.h>

#include <mutex>

#include "clock.h"
#include "kept.h"
#include "log.h"
#include "ring.h"
#include "state.h"
#include "uptime.h"

namespace hub::history {

namespace {
Ring<Sample> ring;
MinuteClock minute;
Day dayNow;
uint32_t dayV = 0;
std::mutex mu;
FridgeExtremes fridgeToday;  // recomputed with each new minute

// Kept through a restart (kept.h): the samples, and where the ring stands.
constexpr uint32_t kHistoryMagic = 0x48495331;  // "HIS1"
EXT_RAM_NOINIT_ATTR Sample keptSamples[kHistoryCapacity];
EXT_RAM_NOINIT_ATTR KeptRing keptRing;

void keepPosition() {  // after every change to the ring (under mu)
    keptRing.capacity = uint32_t(ring.capacity());
    keptRing.head = uint32_t(ring.head());
    keptRing.filled = uint32_t(ring.count());
    seal(keptRing, kHistoryMagic);
}

void recompute() {  // under mu
    Sample newest;
    if (!ring.at(0, newest)) return;
    auto at = [](size_t i, Sample& out) { return ring.at(i, out); };
    // Without the time there's no telling when midnight was: only the graphs.
    const DaySpan span = clock::synced() ? today(int64_t(time(nullptr)), int64_t(nowMs() / kSecond)) : DaySpan{};
    fridgeToday = hub::fridgeExtremes(at, ring.count(), span);
    dayNow = hub::dayOf(at, ring.count(), newest.upMin, span);
    if (span.known()) dayNow.endsAt(time(nullptr));
    dayV++;
}

std::string val(int16_t v, double scale, const char* fmt) {
    if (v == kUnknown) return "—";
    char buf[24];
    snprintf(buf, sizeof buf, fmt, v / scale);
    return buf;
}
}  // namespace

bool begin(int64_t lastBootS) {
    std::lock_guard<std::mutex> lock(mu);
    size_t kept = 0;
    if (lastBootS >= 0 && valid(keptRing, kHistoryMagic, kHistoryCapacity)) {
        kept = adoptKept(ring, keptSamples, keptRing, [](const Sample& s) { return s.upMin; });
        // Minutes counted from the last boot: shift them to before this one (it ended lastBootS in).
        const int32_t shift = int32_t(lastBootS / 60 + 1);
        ring.forEach([&](Sample& s) { s.upMin -= shift; });
    }
    if (!kept) ring.attach(keptSamples, kHistoryCapacity);
    keepPosition();
    recompute();
    if (kept) log::info("history: kept %u minutes through the restart", unsigned(kept));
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
    keepPosition();
    recompute();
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
    keepPosition();
    if (added) recompute();  // today's figures include it now
    return added;
}

uint32_t dayVersion() {
    std::lock_guard<std::mutex> lock(mu);
    return dayV;
}

Day day() {
    std::lock_guard<std::mutex> lock(mu);
    return dayNow;
}

FridgeExtremes fridgeExtremes() {
    std::lock_guard<std::mutex> lock(mu);
    return fridgeToday;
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
    const std::string charger = s.chargerState == 0xFF ? "—" : juno::victron::chargeStateName(s.chargerState);
    return std::string(t) + "  batt " + val(s.batterySoc, 1, "%.0f%%") + " " + val(s.batteryCentiV, 100, "%.2fV") +
           " " + val(s.batteryDeciA, 10, "%+.1fA") + "  solar " + val(s.solarW, 1, "%.0fW") + " " + charger +
           "  fridge " + val(s.fridgeDeciF, 10, "%.1f°F") + "  propane " + val(s.propaneMM, 1, "%.0fmm") + "  heater " +
           heater + " room " + val(s.heaterRoom, 1, "%.0f°") + "  dish " + dish + " " +
           val(s.dishLatencyMs, 1, "%.0fms") + " " + val(s.dishDeciW, 10, "%.1fW") + "  fan " +
           val(s.fanSpeed, 1, "%.0f") + " " + val(s.fanDeciW, 10, "%.1fW") + "  CO2 " + val(s.co2Ppm, 1, "%.0f ppm");
}

}  // namespace hub::history
