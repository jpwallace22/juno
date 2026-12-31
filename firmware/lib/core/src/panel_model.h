#pragma once
#include <cstdint>
#include <optional>

/// What the panels make (docs/HUB.md, "When the battery runs out"): flat on the roof, so watts for each unit of the sine of the sun's
/// height, by how cloudy it is. Learned only from hours when the battery took everything. Saved as it lies here.
namespace hub {

struct PanelModel {
    static constexpr int kBands = 4;         // of cloud, 25 % each
    static constexpr float kLowSun = 0.1f;   // lower, and an hour says too little
    static constexpr float kSlowest = 0.1f;  // how much the newest hour always counts: it never stops learning

    float perSun[kBands] = {};  // W
    float hours[kBands] = {};   // measured
    float lowest = 0;           // the worst hour ever measured: stands in for a band that never was

    bool known() const { return lowest > 0; }
    std::optional<float> watts(float height, int cloud) const;
    void learn(float made, float height, int cloud);
    bool sound() const;

private:
    static int band(int cloud);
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
