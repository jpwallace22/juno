#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

/// What the hub and the fan's board say to each other over Bluetooth (docs/HUB.md, "Roof fan"). One copy,
/// compiled into both. Numbers are little-endian; every message fits the smallest Bluetooth packet (20 bytes).
namespace fanlink {

constexpr const char* kService = "7b2d0010-0e1d-4586-9787-30944a426a07";
constexpr const char* kAsk = "7b2d0011-0e1d-4586-9787-30944a426a07";   // hub → board, written
constexpr const char* kTell = "7b2d0012-0e1d-4586-9787-30944a426a07";  // board → hub, notified
constexpr const char* kName = "Juno Fan";

/// What the board measures: broadcast about once a second, and told on the connection when it changes.
struct Report {
    uint16_t millivolts = 0;
    int16_t shunt = 0;       // across the current sensor, 2.5 µV each
    uint32_t boot = 0;       // random at each start, never 0
    uint32_t lastPress = 0;  // the last press finished; 0 since the start
    bool autoLight = false;
    bool powerCut = false;  // this start was the power coming back
    bool sensor = false;    // the two readings are real
    bool wifi = false;      // on the van Wi-Fi, ready for an update
    bool trial = false;     // a new firmware that hasn't proved itself yet
    uint8_t peak = 0;       // the highest shunt lately, as a peakStep(); 0 from a board that doesn't say
    bool operator==(const Report& o) const {
        return millivolts == o.millivolts && shunt == o.shunt && boot == o.boot && lastPress == o.lastPress &&
               autoLight == o.autoLight && powerCut == o.powerCut && sensor == o.sensor && wifi == o.wifi &&
               trial == o.trial && peak == o.peak;
    }
};
/// 1 to 7: 2 mV (0.2 A) each, the last for anything above.
uint8_t peakStep(int shunt);
/// The least a step stands for.
std::optional<int> peakShunt(uint8_t step);

/// The broadcast's manufacturer data: no company (0xFFFF), "JF", version 1, then the report.
constexpr size_t kBroadcastSize = 18;
using Broadcast = std::array<uint8_t, kBroadcastSize>;
Broadcast broadcast(const Report& r);
std::optional<Report> readBroadcast(const uint8_t* d, size_t n);

/// Buttons on the wire: the same numbers as board::Button and hub::fan::Button.
constexpr uint8_t kButtons = 7;

/// `update`: turn the Wi-Fi on for ten minutes, to be updated.
struct Ask {
    enum class Kind : uint8_t { hello = 1, press = 2, timing = 3, update = 4 } kind = Kind::hello;
    std::array<uint8_t, 16> secret{};  // hello: what the board and hub share
    uint32_t number = 0;               // press
    uint8_t button = 0;
    uint16_t tap = 0, power = 0, hold = 0, gap = 0;  // timing, ms
    uint16_t step = 0, stepGap = 0;  // faster and slower's own; both 0: not said (older hubs), the tap's and the gap
};
struct Bytes {
    std::array<uint8_t, 20> d{};
    size_t n = 0;
};
Bytes write(const Ask& a);
std::optional<Ask> readAsk(const uint8_t* d, size_t n);

enum class Result : uint8_t {
    ok = 0,
    already = 1,
    busy = 2,
    refused = 3,
    signInFirst = 4,
    wrongSecret = 5,
    unreadable = 6
};

/// Something worth a line in the hub's log (`task logs`): the board has no way to the server itself. It keeps the last
/// few until the hub is there to hear them.
struct Note {
    enum class What : uint8_t {
        started = 1,           // `value`: why, a Restart
        sensorLost = 2,        // no volts or amps any more
        sensorBack = 3,        //
        broadcastStopped = 4,  // by itself; started again
        hungUp = 5,            // on someone who didn't sign in
        noWifi = 6,            // asked for an update, but the van network wasn't seen; `value`: networks that were
        updateFailed = 7,      // `value`: the updater's error
        provedGood = 8,        // a new firmware is kept
        lost = 9,              // `value`: notes dropped, more than it keeps
    } what = What::started;
    int32_t value = 0;
    uint32_t agoS = 0;  // when it's told
};
enum class Restart : uint8_t { powerOn = 0, software = 1, crash = 2, brownout = 3, watchdog = 4, other = 5 };
/// The line for the log, and whether it's a warning.
std::string text(const Note& n);
bool warns(const Note& n);

/// Board → hub: a report, a note, or the answer to one ask (with a press's number).
struct Tell {
    std::optional<Report> report;
    std::optional<Note> note;
    Result result = Result::ok;
    uint32_t number = 0;
};
Bytes write(const Tell& t);
std::optional<Tell> readTell(const uint8_t* d, size_t n);

/// 32 hex digits to a secret; nothing if it isn't exactly that.
std::optional<std::array<uint8_t, 16>> secretFrom(const char* hex);

}  // namespace fanlink
