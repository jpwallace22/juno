#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <string>

#include "van_state.h"

/// Levelling the van with blocks (the Level page, approved mockup 2026-12-20). The hub's lean from
/// "tilt zero" (leanFrom), put in the van's terms, and the block stacks that bring it closest to
/// level: plain math, tested natively.
namespace hub {

/// The van, as mounted: the hub's screen faces the cab on a wall across the van, the bed runs side to
/// side with its head on the driver side. So the sensor's x (+: right side up, facing the screen) is
/// head up, and z (+: the wall side up) is the rear up.
struct VanShape {
    double trackIn = 72;       // tire centre to tire centre across an axle (measured)
    double wheelbaseIn = 136;  // Ram ProMaster 136
    int maxLayers = 6;         // the most under one tire (this van has needed ~6 in on the right)
    /// The sensor sits turned on the wall, mixing a little head-to-foot into front-to-back. Found from
    /// driving off the user's blocks (2026-12-20): they predict head 3.48° / rear 0.47°, the hub read
    /// 3.40° / 0.90°; turned 7.1° it reads 3.39° / 0.90°.
    double sensorTurnDeg = 7.1;
    /// The most the diagonals may differ (left front + right rear against right front + left rear), so
    /// all four tires stay loaded instead of the frame twisting and the van rocking.
    int maxTwist = 1;
};

/// The sensor's lean (leanFrom: x, z) in the van's terms: head up and rear up, undoing the sensor's turn.
Lean vanLean(const Lean& sensor, const VanShape& van = {});

/// The four tires, in a fixed order.
enum Tire { driverFront, driverRear, passengerFront, passengerRear, kTires };

struct LevelPlan {
    double headUp = 0, rearUp = 0;  // degrees now (+: head / rear higher)
    int layers[kTires] = {};        // blocks high under each tire (1 layer = 1 in)
    int blocks = 0;                 // blocks in all: a stack of n (2+) is a pyramid of n + 1
};

/// Blocks in a stack `layers` high: 1, then a base of 2 with one more per layer (3, 4, 5, 6, 7).
int blocksFor(int layers);

/// The stacks that bring the van closest to level (whole layers, 0 to maxLayers a tire, diagonals within
/// maxTwist). Never leaves the head lower than level when level can't be reached; of equally good plans,
/// the fewest blocks. `lean` is in the van's terms (vanLean).
LevelPlan planLevel(const Lean& lean, const VanShape& van = {});

/// The tilt the Level page goes by: the sensor's once-a-second readings averaged over the last
/// kSteadyWindow (quick enough to drive onto blocks and see it at once). Once the van is level it's held,
/// so people moving about don't undo "Level". From the ProMaster's springs (front ~200-310 lb/in from its
/// 2,950 lb front axle at a 1.2-1.5 Hz ride; rear ~370-700 lb/in, the leaf pack measured by an owner)
/// and its tires, a 180 lb person going from the driver's seat to the bed tips it ~0.13° head to foot and
/// ~0.2° front to back (at most ~0.21° / 0.33°: 220 lb, soft springs). A block under one tire is 0.40° /
/// 0.21°; a pair under one end 0.42° front to back. So when held it moves only past kHoldHeadDeg /
/// kHoldEndsDeg (between the two), then follows the average for a window.
constexpr size_t kSteadyWindow = 3;
constexpr double kHoldHeadDeg = 0.3, kHoldEndsDeg = 0.38;
class SteadyTilt {
public:
    /// `hold`: the van is level now (the plan needs no blocks), so hold through people moving.
    void add(const Tilt& t, bool hold);
    std::optional<Tilt> mean() const;   // the last kSteadyWindow readings (fewer, just after a restart)
    std::optional<Tilt> shown() const;  // what the page goes by
private:
    std::array<Tilt, kSteadyWindow> ring_{};
    size_t count_ = 0, next_ = 0;
    std::optional<Tilt> shown_;
    size_t following_ = 0;  // readings left to follow the average after a move past the hold
};

/// What the Level page shows. Under kLevelDeg on an axis it's "Level", with no number: less than one block
/// can fix (0.4° / 0.21°), and about what people moving (~0.13° / 0.2°) and the sensor's drift (~0.1°)
/// make. From kLevelDeg up it's a direction and its degrees ("Head up 0.3°"). Level both ways: no blocks.
constexpr double kLevelDeg = 0.2;
struct LevelPage {
    bool known = false;               // a reading and a level ("tilt zero") to measure from
    std::string headWord, headValue;  // "Head up", "0.9°"; "Level", "" (no number when level)
    std::string endsWord, endsValue;  // "Nose down", "0.3°"
    bool headLevel = false, endsLevel = false;
    std::string blocks;               // "3 blocks", "1 block", "None"
    LevelPlan plan;
};
LevelPage makeLevelPage(const std::optional<Tilt>& now, const std::optional<Tilt>& level, const VanShape& van = {});

}  // namespace hub
