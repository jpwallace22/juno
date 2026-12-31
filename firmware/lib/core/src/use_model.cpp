#include "use_model.h"

#include <cmath>
#include <numeric>

namespace hub {

void UseModel::learn(uint32_t hour, int hourOfDay, const HourSeen& seen) {
    if (hour <= lastHour) return;
    // Hours nobody saw: what was unusual before them fades as it would have.
    if (const uint32_t missed = hour - lastHour - (seen.counts() ? 1 : 0); lastHour && missed)
        recent *= std::exp(-float(missed) / kCarriedH);
    lastHour = hour;
    if (!seen.counts()) return;
    const auto h = size_t(hourOfDay);
    days[h] += 1;
    if (days[h] <= 1) return void(usual[h] = seen.total);
    const float over = seen.total - usual[h];
    usual[h] += std::max(kNewest, 1 / days[h]) * over;
    recentHours = std::min(recentHours + 1, kRecentH);
    recent += (over - recent) / std::max(recentHours, kRecentH / 2);  // the first few hours alone say little
}

float UseModel::at(int hoursAhead, int hourOfDay) const {
    float w = usual[hourOfDay];
    if (days[hourOfDay] <= 0) {  // never seen: as the others are
        float sum = 0, n = 0;
        for (size_t h = 0; h < 24; h++)
            if (days[h] > 0) sum += usual[h], n++;
        w = n > 0 ? sum / n : 0;
    }
    return std::max(w + recent * std::exp(-float(hoursAhead) / kCarriedH), 0.0f);
}

bool UseModel::known() const { return std::accumulate(days, days + 24, 0.0f) >= 24; }

bool UseModel::sound() const {
    const auto fine = [](float x) { return std::isfinite(x) && x >= 0; };
    return lastHour <= UINT32_MAX / 3600 && std::all_of(usual, usual + 24, fine) &&
           std::all_of(days, days + 24, fine) && std::isfinite(recent) && fine(recentHours);
}

}  // namespace hub
