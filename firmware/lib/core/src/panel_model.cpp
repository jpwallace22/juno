#include "panel_model.h"

#include <algorithm>
#include <cmath>

namespace hub {

namespace {
int step(float height) { return std::clamp(int(height * PanelModel::kSteps), 0, PanelModel::kSteps - 1); }
int band(int cloud) { return std::clamp(cloud * PanelModel::kBands / 100, 0, PanelModel::kBands - 1); }
/// An hour counts by the height of its sun: in a dim one, a few watts either way swing the figure.
void average(float& value, float& hours, float seen, float height) {
    hours += height;
    value += std::max(height / hours, PanelModel::kSlowest) * (seen - value);
}
}  // namespace

bool PanelModel::known() const {
    return std::any_of(sunHours, sunHours + kSteps, [](float h) { return h > 0; });
}

float PanelModel::at(float height) const {
    const int s = step(height);
    for (int off = 0; off < kSteps; off++)
        for (int i : {s - off, s + off})
            if (i >= 0 && i < kSteps && sunHours[i] > 0) return perSun[i];
    return 0;
}

float PanelModel::under(int cloud) const {
    if (cloudHours[band(cloud)] > 0) return byCloud[band(cloud)];
    float worst = 0;
    for (int b = 0; b < kBands; b++)
        if (cloudHours[b] > 0 && (worst <= 0 || byCloud[b] < worst)) worst = byCloud[b];
    return worst > 0 ? worst : 1;
}

std::optional<float> PanelModel::watts(float height, int cloud) const {
    if (!known()) return std::nullopt;
    return at(height) * under(cloud) * std::max(height, 0.0f);
}

void PanelModel::learn(float made, float height, int cloud) {
    if (height < kLowSun || made <= 0) return;
    const float seen = made / height;
    const int s = step(height), b = band(cloud);
    // A cloud never measured, at a height that was: the difference is the cloud's.
    const float share = cloudHours[b] <= 0 && sunHours[s] > 0 ? seen / perSun[s] : under(cloud);
    average(perSun[s], sunHours[s], seen / share, height);
    average(byCloud[b], cloudHours[b], seen / perSun[s], height);
}

bool PanelModel::sound() const {
    // A figure that was measured is above 0: others are divided by it.
    const auto fine = [](const float* v, const float* hours, int n) {
        for (int i = 0; i < n; i++)
            if (!std::isfinite(v[i]) || !std::isfinite(hours[i]) || hours[i] < 0 || (hours[i] > 0 && v[i] <= 0))
                return false;
        return true;
    };
    return fine(perSun, sunHours, kSteps) && fine(byCloud, cloudHours, kBands);
}

void PanelsToday::hour(int day, float made, float expected) {
    if (day != day_) day_ = day, hours_ = 0, made_ = expected_ = 0;
    hours_++, made_ += made, expected_ += expected;
}

float PanelsToday::factor(int day) const { return day == day_ && hours_ >= 2 && expected_ > 0 ? made_ / expected_ : 1; }

}  // namespace hub
