#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "dashboard.h"
#include "van_state.h"

/// The hub screen's Space Beam page: the same readings as the phone's sheet, in words. No drawing here; tested in
/// test/test_usage. A reading the hub doesn't have now is a dash.
namespace hub {

struct SpaceBeamPage {
    StateCard state;                                     // the box; its larger line is the latency
    std::string on, speed, up, obstructed;               // "6h 12m", "1.2 Mbps", "99.7%", "0.4%"
    std::string watts, wattsUnit, wattsAvg, wattsRange;  // "23", "W", "avg 24 W", "low 19, high 31 W"
    struct Drop {
        std::string cause, how;  // "Obstructed", "3 times, 14 s"
    };
    std::vector<Drop> drops;  // the longest first
    std::string since;        // "since 8:02 AM": what the dropouts are counted from

    // The data used this billing month, as Starlink counts it.
    std::string used = "–", limit;  // "37.6", "/ 300 GB"
    int pct = 0;
    std::vector<float> days;  // GB; `length` is the whole month
    int length = 0;
    double high = 0;
    int64_t startsAt = 0;               // Unix time of the first day
    std::string from, highest, resets;  // "Dec 4", "high 10.1 GB", "Resets Jan 4"
    bool usageOld = false;
    std::string usageAge;  // once old: "2h ago"
    bool signInEnded = false;
};
/// `epoch`: Unix time now; 0 if the hub doesn't know it.
SpaceBeamPage makeSpaceBeamPage(const VanState& v, Millis now, int64_t epoch);

}  // namespace hub
