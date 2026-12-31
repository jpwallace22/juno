#include "panel_model.h"

#include <algorithm>
#include <cmath>

namespace hub {

int PanelModel::band(int cloud) { return std::clamp(cloud * kBands / 100, 0, kBands - 1); }

std::optional<float> PanelModel::watts(float height, int cloud) const {
    if (!known()) return std::nullopt;
    const int b = band(cloud);
    return (hours[b] > 0 ? perSun[b] : lowest) * std::max(height, 0.0f);
}

void PanelModel::learn(float made, float height, int cloud) {
    if (height < kLowSun || made <= 0) return;
    const float seen = made / height;
    const int b = band(cloud);
    perSun[b] += std::max(1 / (hours[b] + 1), kSlowest) * (seen - perSun[b]);
    hours[b] += 1;
    lowest = known() ? std::min(lowest, seen) : seen;
}

bool PanelModel::sound() const {
    for (int b = 0; b < kBands; b++)
        if (!std::isfinite(perSun[b]) || perSun[b] < 0 || !std::isfinite(hours[b]) || hours[b] < 0) return false;
    return std::isfinite(lowest) && lowest >= 0;
}

void PanelsToday::hour(int day, float made, float expected) {
    if (day != day_) day_ = day, hours_ = 0, made_ = expected_ = 0;
    hours_++, made_ += made, expected_ += expected;
}

float PanelsToday::factor(int day) const { return day == day_ && hours_ >= 2 && expected_ > 0 ? made_ / expected_ : 1; }

}  // namespace hub
