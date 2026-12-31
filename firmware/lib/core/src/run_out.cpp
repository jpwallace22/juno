#include "run_out.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace hub {

int countsDownTo(float percent, int before) {
    if (percent <= kEmptyPct) return 0;
    return before == 0 && percent <= kAboveEmptyPct ? 0 : kEmptyPct;
}

Outlook lookAhead(const Forecast* forecast, const PanelModel& panels, float today, const UseModel& use,
                  const BatteryNow& battery, int to, int64_t now, int hourOfDay, const Outlook::Times& wanted) {
    Outlook o;
    o.runOut.to = to;
    if (!forecast || !panels.known() || !use.known() || battery.fullAh <= 0) return o;
    const float full = battery.fullAh * kBatteryVolts, floor = full * float(to) / 100;
    float left = std::min(battery.leftAh * kBatteryVolts, full);
    const auto hourNow = uint32_t(now / 3600);
    bool out = false;
    for (int i = 0; i < int(Forecast::kMost); i++) {
        const uint32_t hour = hourNow + uint32_t(i);
        const int h = (hourOfDay + i) % 24;
        const int64_t from = i ? int64_t(hour) * 3600 : now, until = (int64_t(hour) + 1) * 3600;
        const Forecast::Hour sky = forecast->at(from);
        if (!sky.ok) break;
        float in = panels.watts(sky.sun, sky.cloud).value_or(0);
        if (hourOfDay + i < 24) in *= today;
        const float uses = use.at(i, h);
        const float net = in - uses;  // W
        const auto part24 = float(std::clamp<int64_t>(now + 86400 - from, 0, until - from)) / 3600;
        o.usedWh += uses * part24, o.madeWh += in * part24;
        const auto level = [&](int64_t t) { return std::min(full, left + net * float(t - from) / 3600); };
        for (size_t w = 0; w < wanted.size(); w++)
            if (wanted[w] >= from && wanted[w] <= until)
                o.percentThen[w] = std::max(level(wanted[w]), 0.0f) / full * 100;
        const float then = level(until);
        if (!out && then <= floor) {
            out = true;
            o.runOut.kind = RunOut::Kind::at;
            const float part = left > then ? std::max(left - floor, 0.0f) / (left - then) : 0;
            o.runOut.at = from + int64_t(part * float(until - from));
        }
        left = std::max(then, 0.0f);
        if (out && i >= 24 && until >= *std::max_element(wanted.begin(), wanted.end())) break;
    }
    if (!out && forecast->hoursLeft(now) >= kNeverNeedsHours) o.runOut.kind = RunOut::Kind::never;
    return o;
}

bool SteadyRunOut::feed(const RunOut& now, int64_t at) {
    auto show = [&] {
        shown_ = now;
        shown_.at = (now.at + 1800) / 3600 * 3600;
        return any_ = true;
    };
    const bool same = now.kind == shown_.kind && now.to == shown_.to;
    if (!same && (now.kind != coming_.kind || now.to != coming_.to || !since_)) since_ = at;
    coming_ = now;
    if (same) {
        since_ = 0;
        return now.kind == RunOut::Kind::at && std::llabs(now.at - shown_.at) >= kMovedS ? show() : false;
    }
    if (any_ && at - since_ < kHoldS) return false;
    since_ = 0;
    return show();
}

uint32_t LearnedPanels::pastWantedFrom(uint32_t oldest, uint32_t hourNow) const {
    const uint32_t from = std::max(oldest, hourNow - 7 * 24);
    return pastSeen || from >= pastEnds(hourNow) ? 0 : from;
}

}  // namespace hub
