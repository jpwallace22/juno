#pragma once
#include <mutex>
#include <optional>
#include <string>

#include "core_time.h"

/// The longest the hub's urgent work has waited, and for what (docs/HUB.md, "Seeing what happened"). Kept here and not
/// only sent, as the worst hours are the ones offline. Thread-safe.
namespace hub {

class LongestWaits {
public:
    enum class Kind : uint8_t {
        loop,          // one pass of the main loop to the next
        radioPress,    // asking for the radio to getting it, for a press
        radioReading,  // the same, for a reading or to keep a connection
        turn,          // having the radio
        press,         // a command arriving to its first write to the device
        count,
    };

    /// `what`: the slowest part, for the loop. It must be a literal: only the pointer is kept.
    void add(Kind k, Millis waited, const char* what = "");
    /// Once an hour: a line if anything waited long enough to matter, and then it starts again.
    std::optional<std::string> hourly(Millis now);
    /// The longest of each since the last hourly line.
    std::string describe() const;

    static constexpr Millis kWorthALine = 250;

private:
    static constexpr Millis kReportEvery = kHour;
    struct Longest {
        Millis ms = 0;
        const char* what = "";
    };
    mutable std::mutex mu_;
    Longest longest_[size_t(Kind::count)];
    Millis since_ = 0;

    std::string words() const;
};

/// Times one pass of the main loop and finds its slowest part. The loop's own task only.
class LoopTimer {
public:
    explicit LoopTimer(LongestWaits& to) : to_(to) {}
    /// A new pass begins: the last one is over.
    void pass(Millis now);
    /// `name` (a literal) begins, and what came before it is over.
    void part(const char* name, Millis now);

private:
    void end(Millis now);

    LongestWaits& to_;
    bool started_ = false;
    Millis passAt_ = 0, partAt_ = 0, slowestMs_ = 0;
    const char *part_ = "", *slowest_ = "";
};

/// The hub's one record.
inline LongestWaits longestWaits;

}  // namespace hub
