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
    int maxLayers = 4;         // blocks stack no higher than ~4.5-5 in
};

/// The four tires, in a fixed order.
enum Tire { driverFront, driverRear, passengerFront, passengerRear, kTires };

struct LevelPlan {
    double headUp = 0, rearUp = 0;  // degrees now (+: head / rear higher)
    int layers[kTires] = {};        // blocks high under each tire (1 layer = 1 in)
    int blocks = 0;                 // blocks in all: a stack of n (2+) is a pyramid of n + 1
};

/// Blocks in a stack `layers` high: 1, then a base of 2 with one more per layer (3, 4, 5).
int blocksFor(int layers);

/// The stacks that bring the van closest to level (whole layers, 0 to maxLayers a tire). Never leaves
/// the head lower than level when level can't be reached; of equally good plans, the fewest blocks.
LevelPlan planLevel(const Lean& lean, const VanShape& van = {});

/// The tilt the Level page goes by: the sensor's once-a-second readings averaged over the last
/// kSteadyWindow of them (a few seconds: quick enough to drive onto blocks and see it). A hold that
/// ignores people moving about waits on measuring how much they rock the van (kSteadyStepDeg 0: none).
constexpr size_t kSteadyWindow = 3;
constexpr double kSteadyStepDeg = 0;
class SteadyTilt {
public:
    void add(const Tilt& t);
    std::optional<Tilt> mean() const;   // the last kSteadyWindow readings (fewer, just after a restart)
    std::optional<Tilt> shown() const;  // what the page shows: the mean, held through small moves
private:
    std::array<Tilt, kSteadyWindow> ring_{};
    size_t count_ = 0, next_ = 0;
    std::optional<Tilt> shown_;
    size_t following_ = 0;  // readings left to follow the average after a move
};

/// What the Level page shows. Within kLevelDeg counts as level (below that the sensor can't tell).
constexpr double kLevelDeg = 0.1;
struct LevelPage {
    bool known = false;               // a reading and a level ("tilt zero") to measure from
    std::string headWord, headValue;  // "Head up", "0.9°"; "Level", "0.0°"
    std::string endsWord, endsValue;  // "Nose down", "0.3°"
    bool headLevel = false, endsLevel = false;
    std::string blocks;               // "3 blocks", "1 block", "None"
    LevelPlan plan;
};
LevelPage makeLevelPage(const std::optional<Tilt>& now, const std::optional<Tilt>& level, const VanShape& van = {});

}  // namespace hub
