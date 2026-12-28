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

bool heaterHeard(const ProblemInputs& in) { return in.v.heater.has_value(); }

constexpr const char* kUnplannedResets[] = {"crash", "task watchdog", "interrupt watchdog", "watchdog", "brownout"};
}  // namespace

void addProblemCatalog(ProblemTracker& t, const char* resetReason, const char* crash) {
    // One entry per notification, in the order Juno and the hub screen list them: grouped by device.
    // add(key, title, tap, group, groupTitle, name, level, detector, {example, exampleClear}, reminder, instant)
    // The example is the real wording with made-up readings (a test raised on demand shows it).
    struct Example {
        std::string text, clear;
    };
    auto add = [&t](const char* key, const char* title, const char* tap, const char* group, const char* groupTitle,
                    const char* name, NotifyLevel level, Detector detect, Example ex, Millis remind = 0,
                    bool instant = false) {
        ProblemKind k;
        k.key = key, k.title = title, k.tap = tap, k.group = group, k.groupTitle = groupTitle, k.name = name;
        k.level = level, k.remindEvery = remind, k.instant = instant, k.detect = std::move(detect);
        k.example = std::move(ex.text), k.exampleClear = std::move(ex.clear);
        t.add(std::move(k));
    };
    // A device not heard from for 30 minutes, and its example.
    auto notHeard = [](const char* who) { return std::string(who) + " not heard for 30 min"; };
    auto heardAgain = [](const char* who) { return std::string(who) + " back"; };
    auto silent = [&](Millis VanState::* at, const char* who) {
        return silentFor([at](const ProblemInputs& in) { return in.v.*at; }, 30 * kMinute, notHeard(who),
                         heardAgain(who));
    };
    auto silentExample = [&](const char* who) { return Example{notHeard(who), heardAgain(who)}; };
    using Text = std::string (*)(double);

    // Battery.
    Text batteryBack = [](double v) { return fmt("Battery back to %.0f %%", v); };
    Text critical = [](double v) { return fmt("Battery critical: %.0f %%", v); };
    add("battery-critical", "Battery", "battery", "battery", "Battery", "Critical", N::timeSensitive,
        threshold(batterySoc, true, 20, 22, kMinute, critical, batteryBack), {critical(18), batteryBack(23)});
    Text low = [](double v) { return fmt("Battery low: %.0f %%", v); };
    add("battery-low", "Battery", "battery", "battery", "Battery", "Low", N::timeSensitive,
        threshold(batterySoc, true, 25, 30, 5 * kMinute, low, batteryBack), {low(24), batteryBack(31)});
    Text notFull = [](double v) { return fmt("Battery hasn't been full in 3 days (best %.0f %%)", v); };
    add("battery-not-full", "Battery", "battery", "battery", "Battery", "Not full in 3 days", N::normal,
        [notFull](const ProblemInputs& in, bool) -> Check {
            if (batterySoc(in).value_or(0) >= 100) return {false, "", "Battery full again"};
            // Over the last 3 days of history (which survives restarts); only once there are 3 days.
            const auto best = bestOver(in.history, &Sample::batterySoc, 3 * 24 * 60);
            if (!best) return {false, "", "", false};
            if (*best >= 100) return {false, "", "Battery full again"};
            return {true, notFull(*best), ""};
        },
        {notFull(92), "Battery full again"});
    add("silent-battery", "Battery", "battery", "battery", "Battery", "Not heard", N::silent,
        silent(&VanState::batteryAt, "Battery"), silentExample("Battery"));

    // Heater. Fault 14 (CO) on its own, so it can be switched separately.
    add("heater-co", "Heater", "heater", "heater", "Heater", "CO fault", N::timeSensitive,
        whenever(
            heaterHeard,
            [](const ProblemInputs& in) -> std::optional<std::string> {
                if (in.v.heater && in.v.heater->fault == 14) return std::string("Heater: fault 14, CO exceeded");
                return std::nullopt;
            },
            "Heater: fault cleared"),
        {"Heater: fault 14, CO exceeded", "Heater: fault cleared"});
    add("heater-fault", "Heater", "heater", "heater", "Heater", "Fault", N::timeSensitive,
        whenever(
            heaterHeard,
            [](const ProblemInputs& in) -> std::optional<std::string> {
                if (in.v.heater && in.v.heater->fault && in.v.heater->fault != 14)
                    return fmt("Heater: fault %d", in.v.heater->fault);
                return std::nullopt;
            },
            "Heater: fault cleared"),
        {"Heater: fault 5", "Heater: fault cleared"});
    add("silent-heater", "Heater", "heater", "heater", "Heater", "Not heard", N::silent,
        silent(&VanState::heaterAt, "Heater"), silentExample("Heater"));

    // Roof fan.
    add("silent-fan", "Fan", "fan", "fan", "Fan", "Not heard", N::silent, silent(&VanState::fanAt, "Fan"),
        silentExample("Fan"));

    // Fridge.
    Text warm = [](double v) { return fmt("Fridge warm: %.1f °F for 30 min", v); };
    Text cold = [](double v) { return fmt("Fridge cold again: %.0f °F", v); };
    add("fridge-warm", "Fridge", "fridge", "fridge", "Fridge", "Warm", N::normal,
        threshold(fridgeF, false, readings::kFridgeWarmF, 38, 30 * kMinute, warm, cold), {warm(42.3), cold(37)});
    add("silent-fridge", "Fridge", "fridge", "fridge", "Fridge", "Sensor not heard", N::silent,
        silent(&VanState::fridgeAt, "Fridge sensor"), silentExample("Fridge sensor"));

    // Propane: reminds daily while low.
    Text propaneLow = [](double v) { return fmt("Propane low: %.0f %%", v); };
    Text refilled = [](double v) { return fmt("Propane refilled: %.0f %%", v); };
    add("propane-low", "Propane", "propane", "propane", "Propane", "Low", N::normal,
        threshold(propanePct, true, 15, 20, kMinute, propaneLow, refilled), {propaneLow(14), refilled(96)}, kDay);
    add("silent-propane", "Propane", "propane", "propane", "Propane", "Sensor not heard", N::silent,
        silent(&VanState::propaneAt, "Propane sensor"), silentExample("Propane sensor"));

    // Solar.
    add("silent-solar", "Solar", "solar", "solar", "Solar", "Not heard", N::silent,
        silent(&VanState::solarAt, "Solar charger"), silentExample("Solar charger"));

    // Air: the air in the van, CO2 and the cold.
    Text airBad = [](double v) { return fmt("Air bad: %.0f ppm for 10 min", v); };
    Text airGood = [](double v) { return fmt("Air good again: %.0f ppm", v); };
    add("air-bad", "Air", "air", "air", "Air", "Bad", N::normal,
        threshold(co2, false, readings::kAirBadPpm - 1, 1800, 10 * kMinute, airBad, airGood),
        {airBad(2150), airGood(1100)});
    Text vanCold = [](double v) { return fmt("Van cold: %.0f °F inside", v); };
    Text vanWarm = [](double v) { return fmt("Van warm again: %.0f °F", v); };
    add("van-cold", "Van", "heater", "air", "Air", "Cold", N::normal,
        threshold(insideF, true, 38, 40, 10 * kMinute, vanCold, vanWarm), {vanCold(36), vanWarm(41)});

    // Space Beam (Starlink) left on: known in the history every few minutes for a whole day.
    add("starlink-on-long", "Space Beam", "starlink", "starlink", "Space Beam", "On for 24 h", N::normal,
        [](const ProblemInputs& in, bool) -> Check {
            const auto on = knownThroughout(in.history, &Sample::dishState, 24 * 60, 5);
            if (!on) return {false, "", "", false};
            return {*on, "Space Beam on for 24 h", "Space Beam off"};
        },
        {"Space Beam on for 24 h", "Space Beam off"});

    // Starlink no longer takes the sign-in its data usage is read with (docs/HUB.md, "Data usage").
    add("starlink-sign-in", "Space Beam", "starlink", "starlink", "Space Beam", "Sign-in expired", N::normal,
        whenever([](const ProblemInputs& in) { return in.v.usageAt || in.v.signInEnded; },  // Starlink has answered
                 [](const ProblemInputs& in) -> std::optional<std::string> {
                     if (in.v.signInEnded) return std::string("Sign-in expired");
                     return std::nullopt;
                 },
                 "Signed in again"),
        {"Sign-in expired", "Signed in again"});

    // The hub itself: a restart it didn't choose.
    bool unplanned = false;
    for (const char* r : kUnplannedResets) unplanned |= std::strcmp(resetReason, r) == 0;
    add("hub-crash", "Hub", "hub", "hub", "Hub", "Crashed", N::silent,
        once(unplanned, fmt("Hub restarted after a crash (%s)", crash && *crash ? crash : resetReason)),
        {"Hub restarted after a crash (task watchdog)", ""}, 0, true);
}

}  // namespace hub
