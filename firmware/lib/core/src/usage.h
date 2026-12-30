#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core_time.h"

/// How much data Space Beam has used this billing month, by Starlink's own count (docs/HUB.md, "Data usage"): what every
/// screen shows, and when to ask. Read from Starlink's answers in starlink_account.h, asked for in src/data_usage.h.
namespace hub::usage {

struct Month {
    double gb = 0, limitGB = 0;  // limitGB 0: the plan has none
    int pct = 0;                 // of the limit, 0-100
    std::vector<float> days;     // GB, each day so far
    int length = 0;              // days in the month
    double high = 0;             // the most in a day
    std::string from, to;        // "Dec 4", "Jan 4": Starlink's own days (UTC), whatever the hub's timezone
    int64_t startsAt = 0;        // Unix time of its first day
    int64_t endsAt = 0;          // Unix time: from then on it's last month's
};
/// When to ask. Refused twice in a row: the sign-in has ended, and it asks only now and then until there's a new one.
class Asking {
public:
    static constexpr Millis kEvery = 15 * kMinute, kAfterFailure = 5 * kMinute, kAfterRefusal = kMinute,
                            kOnceEnded = 6 * kHour;
    bool due(Millis now, bool online) const { return online && now >= next_; }
    void answered(Millis now) { refusals_ = 0, next_ = now + kEvery; }
    void failed(Millis now) { next_ = now + kAfterFailure; }
    void refused(Millis now) { next_ = now + (++refusals_ < 2 ? kAfterRefusal : kOnceEnded); }
    bool ended() const { return refusals_ >= 2; }
    void atOnce() { next_ = 0; }                   // asked for, or a new month
    void signedIn() { refusals_ = 0, next_ = 0; }  // a new sign-in

private:
    Millis next_ = 0;
    int refusals_ = 0;
};

}  // namespace hub::usage
