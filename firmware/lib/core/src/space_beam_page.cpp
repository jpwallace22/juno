#include "space_beam_page.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>

#include "readings.h"

namespace hub {

namespace {
std::string fmt(const char* f, ...) {
    char buf[64];
    va_list args;
    va_start(args, f);
    vsnprintf(buf, sizeof buf, f, args);
    va_end(args);
    return buf;
}

std::string bitRate(double bps) {
    const double mbps = bps / 1e6;
    return mbps < 1 ? fmt("%.0f kbps", bps / 1e3) : fmt(mbps < 10 ? "%.1f Mbps" : "%.0f Mbps", mbps);
}

/// "since 8:02 AM", or "since Tue 8:02 AM" if that wasn't today.
std::string sinceText(int64_t start, int64_t now) {
    const time_t a = time_t(start), b = time_t(now);
    struct tm from, today;
    localtime_r(&a, &from), localtime_r(&b, &today);
    const bool same = from.tm_yday == today.tm_yday && from.tm_year == today.tm_year;
    char day[8] = "", clock[16];
    if (!same) strftime(day, sizeof day, "%a ", &from);
    strftime(clock, sizeof clock, "%I:%M %p", &from);
    return std::string("since ") + day + (clock[0] == '0' ? clock + 1 : clock);
}
}  // namespace

SpaceBeamPage makeSpaceBeamPage(const VanState& v, Millis now, bool watching, int64_t epoch) {
    SpaceBeamPage p;
    p.state = spaceBeam(v, now, watching);
    p.on = p.speed = p.up = p.obstructed = p.watts = "–";
    if (v.dish && p.state.state.look != DeviceState::Look::off) {
        const auto& s = *v.dish;
        if (s.dishUptimeS > 0) p.on = onFor(s.dishUptimeS);
        if (s.downlinkBps) p.speed = bitRate(*s.downlinkBps);
        if (s.upFraction) p.up = fmt("%.1f%%", *s.upFraction * 100);
        p.obstructed = s.obstructedFraction ? fmt("%.1f%%", *s.obstructedFraction * 100) : "Learning…";
        if (s.powerNowW) p.watts = fmt("%.0f", *s.powerNowW), p.wattsUnit = "W";
        if (s.powerAvgW) p.wattsAvg = fmt("avg %.0f W", *s.powerAvgW);
        if (s.powerMinW && s.powerMaxW) p.wattsRange = fmt("low %.0f, high %.0f W", *s.powerMinW, *s.powerMaxW);
        if (epoch && s.dishUptimeS > 0) p.since = sinceText(epoch - int64_t(s.dishUptimeS), epoch);
        for (const auto& x : s.dropouts)
            p.drops.push_back(
                {x.cause, fmt(x.count == 1 ? "%d time, %.0f s" : "%d times, %.0f s", x.count, x.seconds)});
        if (p.drops.empty()) p.drops.push_back({"None", ""});
    }

    p.signInEnded = v.signInEnded;
    if (v.usage) {
        const auto& m = *v.usage;
        p.used = fmt("%.1f", m.gb), p.limit = limitText(m), p.pct = m.pct;
        p.days = m.days, p.length = m.length, p.high = m.high;
        p.from = m.from, p.highest = fmt("high %.1f GB", m.high), p.resets = "Resets " + m.to;
        p.usageOld = !readings::fresh(readings::Device::usage, v.usageAt, now, watching);
        if (p.usageOld) p.usageAge = ageText(ageS(v.usageAt, now)) + " ago";
    }
    return p;
}

}  // namespace hub
