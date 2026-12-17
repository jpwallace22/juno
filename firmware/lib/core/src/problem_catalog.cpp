#include "problem_catalog.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "readings.h"

namespace hub {

namespace {
std::string fmt(const char* f, ...) {
    char buf[128];
    va_list args;
    va_start(args, f);
    vsnprintf(buf, sizeof buf, f, args);
    va_end(args);
    return buf;
}

using N = NotifyLevel;

// ---- Readings the detectors watch (nullopt: not known right now).

std::optional<double> batterySoc(const ProblemInputs& in) {
    if (!in.v.battery) return std::nullopt;
    return in.v.battery->socPercent;
}

std::optional<double> fridgeF(const ProblemInputs& in) {
    if (!in.v.fridge || !in.v.fridge->temperatureC) return std::nullopt;
    return *in.v.fridge->temperatureC * 9 / 5 + 32;
}

std::optional<double> propanePct(const ProblemInputs& in) {
    if (!in.v.propaneTrustedMM) return std::nullopt;
    return in.tank.fraction(*in.v.propaneTrustedMM) * 100;
}

std::optional<double> co2(const ProblemInputs& in) {
    if (!in.v.air) return std::nullopt;
    return in.v.air->co2Ppm;
}

/// Inside, from the heater's room sensor, in °F whatever unit the heater uses.
std::optional<double> insideF(const ProblemInputs& in) {
    if (!in.v.heaterSensors || !in.v.heaterSensors->roomTemp) return std::nullopt;
    const double t = *in.v.heaterSensors->roomTemp;
    return in.v.heater && !in.v.heater->fahrenheit ? t * 9 / 5 + 32 : t;
}

constexpr const char* kUnplannedResets[] = {"crash", "task watchdog", "interrupt watchdog", "watchdog", "brownout"};
}  // namespace

void addProblemCatalog(ProblemTracker& t, const char* resetReason) {
    // Heater faults. Fault 14 (CO) on its own, so it can be time-sensitive and switched separately.
    t.add({"heater-co", "Heater", "heater", N::timeSensitive, 0, false,
           whenever([](const ProblemInputs& in) -> std::optional<std::string> {
               if (in.v.heater && in.v.heater->fault == 14) return std::string("Heater: fault 14, CO exceeded");
               return std::nullopt;
           }, "Heater: fault cleared")});
    t.add({"heater-fault", "Heater", "heater", N::timeSensitive, 0, false,
           whenever([](const ProblemInputs& in) -> std::optional<std::string> {
               if (in.v.heater && in.v.heater->fault && in.v.heater->fault != 14) return fmt("Heater: fault %d", in.v.heater->fault);
               return std::nullopt;
           }, "Heater: fault cleared")});

    // Battery.
    t.add({"battery-critical", "Battery", "battery", N::timeSensitive, 0, false,
           threshold(batterySoc, true, 20, 22, kMinute,
                     [](double v) { return fmt("Battery critical: %.0f %%", v); },
                     [](double v) { return fmt("Battery back to %.0f %%", v); })});
    t.add({"battery-low", "Battery", "battery", N::timeSensitive, 0, false,
           threshold(batterySoc, true, 25, 30, 5 * kMinute,
                     [](double v) { return fmt("Battery low: %.0f %%", v); },
                     [](double v) { return fmt("Battery back to %.0f %%", v); })});
    t.add({"battery-not-full", "Battery", "battery", N::normal, 0, false,
           [](const ProblemInputs& in) -> Check {
               // Over the last 3 days of history (which survives restarts); only once there are 3 days.
               const auto best = bestOver(in.history, &Sample::batterySoc, 3 * 24 * 60);
               if (!best || *best >= 100) return {false, "", "Battery full again"};
               return {true, fmt("Battery hasn't been full in 3 days (best %d %%)", *best), ""};
           }});

    // Fridge, propane, air, inside.
    t.add({"fridge-warm", "Fridge", "fridge", N::normal, 0, false,
           threshold(fridgeF, false, readings::kFridgeWarmF, 38, 30 * kMinute,
                     [](double v) { return fmt("Fridge warm: %.1f °F for 30 min", v); },
                     [](double v) { return fmt("Fridge cold again: %.0f °F", v); })});
    t.add({"propane-low", "Propane", "propane", N::normal, kDay, false,
           threshold(propanePct, true, 15, 20, kMinute,
                     [](double v) { return fmt("Propane low: %.0f %%", v); },
                     [](double v) { return fmt("Propane refilled: %.0f %%", v); })});
    t.add({"air-bad", "Air", "air", N::normal, 0, false,
           threshold(co2, false, readings::kAirBadPpm - 1, 1800, 10 * kMinute,
                     [](double v) { return fmt("Air bad: %.0f ppm for 10 min", v); },
                     [](double v) { return fmt("Air good again: %.0f ppm", v); })});
    t.add({"van-cold", "Van", "heater", N::normal, 0, false,
           threshold(insideF, true, 38, 40, 10 * kMinute,
                     [](double v) { return fmt("Van cold: %.0f °F inside", v); },
                     [](double v) { return fmt("Van warm again: %.0f °F", v); })});

    // Starlink left on: known in the history every few minutes for a whole day.
    t.add({"starlink-on-long", "Starlink", "starlink", N::normal, 0, false,
           [](const ProblemInputs& in) -> Check {
               if (knownThroughout(in.history, &Sample::dishState, 24 * 60, 5))
                   return {true, "Starlink on for 24 h", ""};
               return {false, "", "Starlink off"};
           }});

    // Devices gone quiet.
    struct Silent { const char* key; const char* title; const char* tap; Millis VanState::*at; };
    for (const Silent& s : {Silent{"silent-battery", "Battery", "battery", &VanState::batteryAt},
                            Silent{"silent-solar", "Solar charger", "solar", &VanState::solarAt},
                            Silent{"silent-heater", "Heater", "heater", &VanState::heaterAt},
                            Silent{"silent-propane", "Propane sensor", "propane", &VanState::propaneAt},
                            Silent{"silent-fridge", "Fridge sensor", "fridge", &VanState::fridgeAt}}) {
        const Millis VanState::*at = s.at;
        t.add({s.key, s.title, s.tap, N::silent, 0, false,
               silentFor([at](const ProblemInputs& in) { return in.v.*at; }, 30 * kMinute,
                         std::string(s.title) + " not heard for 30 min", std::string(s.title) + " back")});
    }

    // The hub itself: a restart it didn't choose.
    bool unplanned = false;
    for (const char* r : kUnplannedResets) unplanned |= std::strcmp(resetReason, r) == 0;
    t.add({"hub-crash", "Hub", "hub", N::silent, 0, true,
           once(unplanned, fmt("Hub restarted after a crash (%s)", resetReason))});
}

}  // namespace hub
