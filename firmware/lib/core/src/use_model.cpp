#include "use_model.h"

#include <cmath>
#include <numeric>

namespace hub {

void UseModel::learn(uint32_t hour, int hourOfDay, const HourSeen& seen) {
    if (hour <= lastHour) return;
    // Hours nobody saw aren't among the last 24.
    const uint32_t gone = lastHour ? std::min<uint32_t>(hour - lastHour, 24) : 24;
    for (uint32_t back = 0; back < gone; back++) last[(uint32_t(hourOfDay) + 24 - back) % 24] = -1;
    lastHour = hour;
    if (!seen.counts()) return;
    const auto h = size_t(hourOfDay);
    last[h] = seen.total;
    days[h] += 1;
    usual[h] += std::max(kNewest, 1 / days[h]) * (seen.total - usual[h]);
}

float UseModel::lately() const {
    float sum = 0;
    for (size_t h = 0; h < 24; h++)
        if (last[h] >= 0) sum += last[h] - usual[h];
    return sum / 24;
}

float UseModel::at(int hoursAhead, int hourOfDay) const {
    float w = usual[hourOfDay];
    if (days[hourOfDay] <= 0) {  // never seen: as the others are
        float sum = 0, n = 0;
        for (size_t h = 0; h < 24; h++)
            if (days[h] > 0) sum += usual[h], n++;
        w = n > 0 ? sum / n : 0;
    }
    return std::max(w + lately() * std::exp(-float(hoursAhead) / kCarriedH), 0.0f);
}

bool UseModel::known() const { return std::accumulate(days, days + 24, 0.0f) >= 24; }

bool UseModel::sound() const {
    const auto fine = [](float x) { return std::isfinite(x) && x >= 0; };
    return lastHour <= UINT32_MAX / 3600 && std::all_of(usual, usual + 24, fine) &&
           std::all_of(days, days + 24, fine) && std::all_of(last, last + 24, [](float x) { return std::isfinite(x); });
}

}  // namespace hub
