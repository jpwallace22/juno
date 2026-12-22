#include "leveling.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace hub {

namespace {
constexpr double kDeg = 180 / 3.14159265358979323846;
/// Head-down left over by this much or less counts as level (below what the sensor can tell).
constexpr double kHeadDownSlack = 0.02;
}  // namespace

void SteadyTilt::add(const Tilt& t, bool hold) {
    ring_[next_] = t;
    next_ = (next_ + 1) % kSteadyWindow;
    if (count_ < kSteadyWindow) count_++;
    const Tilt m = *mean();
    if (!shown_ || !hold) return void(shown_ = m);
    // Held: only a move past what people moving about can do, then it follows until it settles.
    const Lean moved = leanFrom(*shown_, m);
    if (std::fabs(moved.x) >= kHoldHeadDeg || std::fabs(moved.z) >= kHoldEndsDeg) following_ = kSteadyWindow;
    if (following_) shown_ = m, following_--;
}

std::optional<Tilt> SteadyTilt::mean() const {
    if (!count_) return std::nullopt;
    Tilt m;
    for (size_t i = 0; i < count_; i++) m.x += ring_[i].x, m.y += ring_[i].y, m.z += ring_[i].z;
    m.x /= count_, m.y /= count_, m.z /= count_;
    return m;
}

std::optional<Tilt> SteadyTilt::shown() const { return shown_; }

Lean vanLean(const Lean& s, const VanShape& van) {
    const double a = van.sensorTurnDeg / kDeg, c = std::cos(a), n = std::sin(a);
    return {s.x * c + s.z * n, -s.x * n + s.z * c};
}

int blocksFor(int layers) { return layers <= 0 ? 0 : layers == 1 ? 1 : layers + 1; }

LevelPlan planLevel(const Lean& lean, const VanShape& van) {
    LevelPlan best;
    best.headUp = lean.x, best.rearUp = lean.z;
    // Every stack from 0 to maxLayers under each tire; the van as a rigid frame on its four tires.
    bool found = false;
    bool bestHeadDown = false;
    double bestError = 0;
    const int n = van.maxLayers + 1;
    for (int df = 0; df < n; df++)
        for (int dr = 0; dr < n; dr++)
            for (int pf = 0; pf < n; pf++)
                for (int pr = 0; pr < n; pr++) {
                    if (std::abs((df + pr) - (dr + pf)) > van.maxTwist) continue;  // keep all four loaded
                    // If every tire is raised, the same lean is possible with fewer blocks.
                    if (std::min({df, dr, pf, pr}) > 0) continue;
                    // Raising the passenger side lowers the head; raising the front lowers the rear.
                    const double side = ((pf + pr) - (df + dr)) / 2.0, ends = ((df + pf) - (dr + pr)) / 2.0;
                    const double head = lean.x - std::atan(side / van.trackIn) * kDeg;
                    const double rear = lean.z - std::atan(ends / van.wheelbaseIn) * kDeg;
                    const bool headDown = head < -kHeadDownSlack;
                    const double error = head * head + rear * rear;
                    const int blocks = blocksFor(df) + blocksFor(dr) + blocksFor(pf) + blocksFor(pr);
                    const bool better = !found || (headDown != bestHeadDown ? !headDown
                                                   : std::fabs(error - bestError) > 1e-9 ? error < bestError
                                                                                         : blocks < best.blocks);
                    if (!better) continue;
                    found = true, bestHeadDown = headDown, bestError = error;
                    best.layers[driverFront] = df, best.layers[driverRear] = dr;
                    best.layers[passengerFront] = pf, best.layers[passengerRear] = pr;
                    best.blocks = blocks;
                }
    return best;
}

namespace {
std::string degrees(double d) {
    char buf[16];
    snprintf(buf, sizeof buf, "%.1f°", std::fabs(d));
    return buf;
}
}  // namespace

LevelPage makeLevelPage(const std::optional<Tilt>& now, const std::optional<Tilt>& level, const VanShape& van) {
    LevelPage p;
    if (!now || !level || !plausible(*now) || !plausible(*level)) {
        p.headWord = p.endsWord = "Not set";
        p.headValue = p.endsValue = p.blocks = "–";
        return p;
    }
    p.known = true;
    p.plan = planLevel(vanLean(leanFrom(*level, *now), van), van);
    p.headLevel = std::fabs(p.plan.headUp) < kLevelDeg;
    p.endsLevel = std::fabs(p.plan.rearUp) < kLevelDeg;
    p.headWord = p.headLevel ? "Level" : p.plan.headUp > 0 ? "Head up" : "Head down";
    p.endsWord = p.endsLevel ? "Level" : p.plan.rearUp > 0 ? "Nose down" : "Nose up";
    if (p.headLevel && p.endsLevel) {  // nothing worth a block
        for (int& n : p.plan.layers) n = 0;
        p.plan.blocks = 0;
    }
    p.headValue = p.headLevel ? "" : degrees(p.plan.headUp);
    p.endsValue = p.endsLevel ? "" : degrees(p.plan.rearUp);
    p.blocks = p.plan.blocks == 0 ? "None" : p.plan.blocks == 1 ? "1 block" : std::to_string(p.plan.blocks) + " blocks";
    return p;
}

}  // namespace hub
