#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "core_time.h"
#include "redodo.h"
#include "starlink.h"
#include "velit.h"
#include "victron.h"

/// Every rule for what a reading means, in one place: the hub's screen, its notifications and its snapshot use
/// these, and Juno (phone and watch) shows what the snapshot says. Nothing else decides "warm", "low",
/// "old" or "time left" (docs/HUB.md, "What it reads"). Thresholds agreed 2026-12-14.
namespace hub {
struct RunOut;  // run_out.h
}

namespace hub::readings {

// ---- Levels: green / amber / red on every screen.
enum class Level { good, low, critical };
const char* levelName(Level l);  // "good", "low", "critical"

constexpr int kBatteryGoodPct = 50;      // green from 50 %
constexpr int kBatteryCriticalPct = 20;  // red below 20 % (the low notification is separate: below 25 % for 5 min)
Level batteryLevel(int socPercent);

constexpr int kPropaneGoodPct = 25;      // green above 25 %
constexpr int kPropaneCriticalPct = 10;  // red at 10 % or below
Level propaneLevel(int percent);

constexpr int kAirStuffyPpm = 1000;  // CO2: amber from 1000 ppm (most find a room stuffy) ...
constexpr int kAirBadPpm = 2000;     // ... red from 2000 (headaches, drowsiness)
Level airLevel(int co2Ppm);

// ---- Battery time to full or empty at the present current. Screens show only the time to full: when it runs out is below.
struct BatteryEta {
    enum class Kind { full, steady, toFull, toEmpty };
    Kind kind = Kind::steady;
    double hours = 0;  // toFull / toEmpty only
};
constexpr double kBatterySteadyAmps = 0.3;  // below this either way: steady
BatteryEta batteryEta(const juno::redodo::Reading& r);
const char* etaName(BatteryEta::Kind k);  // "full", "steady", "toFull", "toEmpty"

// ---- When the battery runs out (run_out.h), as every screen shows it.
constexpr int kRunOutLowHours = 72;       // amber from here ...
constexpr int kRunOutCriticalHours = 24;  // ... red from here
// From here the date alone: a weekday could be this week's, and the hour is a guess.
constexpr int kRunOutDateHours = 6 * 24;
constexpr int64_t kForecastOldS = 24 * 3600;
struct RunsOut {
    bool never = false;  // not in the hours it looks at: an endless sign
    int64_t at = 0;      // Unix seconds
    int to = 10;         // %: what it counts down to
    std::string text;    // "Thu 3 AM", "Jan 8"; empty for never
    Level level = Level::good;
    int64_t forecastAgeS = 0;  // once it's old; 0: it isn't
};
/// Empty: it can't say. `forecastGot`: when Apple gave the weather it rests on.
std::optional<RunsOut> runsOut(const RunOut& r, int64_t now, int64_t forecastGot);

// ---- Fridge: 40 °F is the food-safety line (the warm notification uses it too).
enum class FridgeState { cold, warm, freezing };
constexpr double kFridgeWarmF = 40;      // above: warm
constexpr double kFridgeFreezingF = 33;  // below: freezing
FridgeState fridgeState(double fahrenheit);
const char* fridgeName(FridgeState s);  // "cold", "warm", "freezing"

// ---- Fresh: the reading arrived when the hub expected it. Each device is read or heard on its own
// schedule (the battery and heater every 5 s while watching, every 5 min idle; broadcasts every few
// seconds to a minute), so "old" is a missed schedule, not a fixed age. The limit is the idle schedule's, watching or
// not: otherwise waking the screen would make a reading old that was on time a moment before.
enum class Device { battery, heater, solar, propane, fridge, dish, air, tilt, fan, usage };
/// How long a reading stays fresh: 5 min for the battery and heater; the rest about two of their intervals, plus slack.
Millis freshFor(Device d);
bool fresh(Device d, Millis at, Millis now);

// ---- Warnings: a fault the device itself reports, as one short line on every screen (the hub's tile,
// Juno's card, the watch). Empty: none. No warnings for the sensors' own state (agreed 2026-12-18).
std::string batteryWarning(const juno::redodo::Reading& r);  // "BMS fault 0x00000004"
std::string solarWarning(const juno::victron::Solar& s);     // "Charger error 2: Battery voltage too high"
std::string heaterWarning(const juno::velit::Status& h);     // "Fault 14: CO exceeded"
std::string dishWarning(const juno::starlink::Summary& s);   // the dish's own alert: "Update pending"

}  // namespace hub::readings
