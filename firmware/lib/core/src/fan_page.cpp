#include "fan_page.h"

#include <algorithm>
#include <cmath>

#include "dashboard.h"
#include "readings.h"

namespace hub {

using fan::Mode;
using fan::View;

namespace {
std::string degrees(int f) { return std::to_string(f) + "°"; }
}  // namespace

std::string timerText(int leftS) {
    if (leftS <= 0) return "Off";
    const int m = (leftS + 59) / 60;
    if (m <= 90) return std::to_string(m) + "m";
    return std::to_string(m / 60) + "h" + (m % 60 ? " " + std::to_string(m % 60) + "m" : "");
}

FanPage makeFanPage(const std::optional<View>& seen, Millis at, Millis now, const Series& day) {
    FanPage p;
    p.day = day;
    if (!seen || !seen->known) return p.set = p.timer = "–", p;
    const View& v = *seen;
    p.known = true;
    p.stale = !readings::fresh(readings::Device::fan, at, now, false);
    if (p.stale) p.age = ageText(ageS(at, now));
    p.mode = v.mode, p.speed = v.speed, p.airOut = v.airOut, p.lidOpen = v.lidOpen;
    p.set = degrees(v.setTemp), p.timer = timerText(v.timerLeftS);
    p.watts = std::to_string(std::max(0L, std::lround(v.watts))) + " W";
    p.state = fanState(v);
    if (v.timerLeftS > 0 && !p.state.line.empty()) p.state.line += ", " + p.timer + " left";
    const bool manual = v.mode == Mode::manual, automatic = v.mode == Mode::automatic;
    p.canSpeed = !automatic;
    p.canAir = v.running && v.lidOpen;
    p.canLid = p.canTimer = manual;
    p.canSet = automatic;
    return p;
}

std::optional<fan::Request> FanControls::release() {
    if (!drag_) return std::nullopt;
    fan::Request q;
    q.speed = drag_;
    drag_.reset();
    return q;
}

void FanControls::stepSet(int by, const View& v) {
    set_ = std::clamp(set_.value_or(v.setTemp) + by, fan::kColdest, fan::kWarmest);
}

void FanControls::stepTimer(bool up, const View& v, bool big) {
    timerMin_ = fan::timerStep(timerMin_ ? *timerMin_ * 60 : v.timerLeftS, up, big ? 15 : fan::kTimerEvery);
}

std::optional<fan::Request> FanControls::steps() {
    if (!set_ && !timerMin_) return std::nullopt;
    fan::Request q;
    q.setTemp = set_, q.timerMin = timerMin_;
    set_.reset(), timerMin_.reset();
    return q;
}

View FanControls::over(View v) const {
    if (drag_) v.mode = Mode::manual, v.speed = *drag_, v.running = v.lidOpen = true;
    if (set_) v.setTemp = *set_;
    if (timerMin_) v.timerLeftS = *timerMin_ * 60;
    return v;
}

}  // namespace hub
