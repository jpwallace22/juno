#pragma once
#include <cstdint>
#include <optional>

/// What the panels make (docs/HUB.md, "When the battery runs out"): flat on the roof, so a figure for how high the sun is, times one for
/// how cloudy it is. Learned only from hours when the battery took everything. Saved as it lies here.
namespace hub {

struct PanelModel {
    static constexpr int kSteps = 10;        // of the sine of the sun's height, 0.1 each
    static constexpr int kBands = 4;         // of cloud, 25 % each
    static constexpr float kLowSun = 0.05f;  // lower, and an hour says too little
    static constexpr float kSlowest = 0.1f;  // how much the newest hour always counts: it never stops learning

    float perSun[kSteps] = {};      // W for each unit of the sine, at that height
    float sunHours[kSteps] = {};    // measured, each counted by the height of its sun
    float byCloud[kBands] = {};     // times this
    float cloudHours[kBands] = {};  // the same

    bool known() const;
    std::optional<float> watts(float height, int cloud) const;
    void learn(float made, float height, int cloud);
    bool sound() const;

private:
    float at(float height) const;  // perSun there, or at the nearest height measured
    float under(int cloud) const;  // byCloud there, or the worst measured
};

/// Today against what was expected: a hazy day stays hazy. Counts after two hours.
class PanelsToday {
public:
    void hour(int day, float made, float expected);
    float factor(int day) const;

private:
    int day_ = -1, hours_ = 0;
    float made_ = 0, expected_ = 0;
};

}  // namespace hub
