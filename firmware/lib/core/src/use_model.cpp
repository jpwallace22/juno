#include "use_model.h"

#include <cmath>
#include <iterator>

namespace hub {

namespace {
/// A running average: exact at first, then the newest always counts a tenth.
void average(float& value, float& hours, float seen, float weight = 1) {
    if (weight <= 0) return;
    hours += weight;
    value += std::max(weight / hours, weight * UseModel::kSlowest) * (seen - value);
}

/// On for this long already: usually as long as before, and never less than again what it's been.
float stillOn(float usual, float soFar) { return usual > 0 ? std::max(usual, soFar) : INFINITY; }
}  // namespace

MinuteUse useIn(const Sample& s, float fanFactor) {
    MinuteUse u;
    u.beamOn = s.dishState != 0xFF;
    u.beamKnown = u.beamOn && s.dishDeciW != kUnknown;
    if (u.beamKnown) u.beam = std::max<float>(s.dishDeciW, 0) / 10;
    if (s.fanDeciW != kUnknown) u.fan = std::max<float>(s.fanDeciW, 0) / 10 * fanFactor;
    if (s.fanSpeed != kUnknown) u.speed = std::clamp<int>(s.fanSpeed, 0, 10);
    u.fanOn = u.speed > 0;
    const auto used = usedW(s);
    u.ok = used.has_value();
    // The battery and the charger aren't read at the same instant: never less than what's reported to be running.
    u.total = std::max(float(used.value_or(0)), u.beam + u.fan);
    u.rest = u.total - u.beam - u.fan;
    return u;
}

std::optional<float> UseModel::dayAgo(uint32_t hour) const {
    if (lastHour < kHours || hour < 24) return std::nullopt;  // nothing learned yet
    uint32_t h = hour - 24;
    if (h > lastHour) h -= (h - lastHour + 23) / 24 * 24;
    for (; h + kHours > lastHour; h -= 24)
        if (const int16_t w = restDeciW[h % kHours]; w != kUnknown) return w / 10.0f;
    return std::nullopt;
}

std::optional<float> UseModel::quietest() const {
    std::optional<float> least;
    if (lastHour < kHours) return least;
    for (uint32_t h = lastHour - kHours + 3; h <= lastHour; h++) {
        const int16_t a = restDeciW[h % kHours], b = restDeciW[(h - 1) % kHours], c = restDeciW[(h - 2) % kHours];
        if (a == kUnknown || b == kUnknown || c == kUnknown) continue;
        const float mean = float(a + b + c) / 30;
        if (!least || mean < *least) least = mean;
    }
    return least;
}

std::optional<float> UseModel::standing(int hourOfDay) const {
    return stoodHours[hourOfDay] >= 0.5f ? std::optional<float>(stood[hourOfDay]) : quietest();
}

float UseModel::livingNow() const {
    const auto least = quietest();
    if (!least) return 0;
    float sum = 0;
    int n = 0;
    for (uint32_t h = lastHour - 23; h <= lastHour; h++)
        if (const int16_t w = restDeciW[h % kHours]; w != kUnknown) sum += w / 10.0f, n++;
    const float over = n ? std::max(0.0f, sum / float(n) - *least) / kLivedW : 0;
    return 1 - std::exp(-over * over);
}

void UseModel::learn(uint32_t hour, int hourOfDay, const HourSeen& seen, const UseNow& before) {
    if (hour <= lastHour) return;
    const size_t h = size_t(hourOfDay);
    if (seen.counts()) {
        // How far each pattern would have been off, before any of them sees it.
        const float forget = 1 - std::exp2(-1 / kHalfLifeH);
        const std::optional<float> said[kPatterns] = {
            dayAgo(hour), livedHours[h] >= 1 ? std::optional<float>(lived[h]) : std::nullopt, standing(hourOfDay),
            before.rest};
        for (int p = 0; p < kPatterns; p++) {
            const std::optional<float> v = said[p];
            if (!v) continue;
            const float off = std::fabs(*v - seen.rest);
            miss[p] = miss[p] < 0 ? off : miss[p] + forget * (off - miss[p]);
        }
    }
    // Hours nobody saw aren't yesterday's.
    const uint32_t skipped = std::min<uint32_t>(hour - lastHour, kHours);
    for (uint32_t k = 0; k < skipped; k++) restDeciW[(hour - k) % kHours] = kUnknown;
    lastHour = hour;
    if (!seen.counts()) return;
    restDeciW[hour % kHours] = int16_t(std::min(std::lround(seen.rest * 10), 32000L));

    const float good = float(seen.good), living = livingNow();
    average(lived[h], livedHours[h], seen.rest, living * living);  // squared: a day in between teaches neither much
    // Not before a whole day has been seen: until then living can't be told from standing empty.
    const auto known =
        std::count_if(std::begin(restDeciW), std::end(restDeciW), [](int16_t w) { return w != kUnknown; });
    if (known >= 24) average(stood[h], stoodHours[h], seen.rest, (1 - living) * (1 - living));
    const float share = living * living * std::max(1 / std::max(livedHours[h], 1.0f), kSlowest);
    beamShare[h] += share * (float(seen.beamOn) / good - beamShare[h]);
    fanShare[h] += share * (float(seen.fanOn) / good - fanShare[h]);

    if (seen.beamKnown >= 10) average(beamW, beamHours, seen.beam * good / float(seen.beamKnown));
    for (size_t s = 1; s < std::size(fanW); s++)
        if (seen.fanMin[s] >= 10) average(fanW[s], fanHours[s], seen.fanW[s] / float(seen.fanMin[s]));

    auto stretch = [&](int minutes, float& soFar, float& usual) {
        if (minutes * 2 >= seen.good) return void(soFar += 1);
        if (soFar > 0) usual = usual > 0 ? usual + 0.3f * (soFar - usual) : soFar;
        soFar = 0;
    };
    stretch(seen.beamOn, beamFor, beamStretch);
    stretch(seen.fanOn, fanFor, fanStretch);
}

void UseModel::fanJump(float totalJump, float fanJump) {
    if (std::fabs(fanJump) < 10) return;  // too small to tell from anything else
    const float worth = totalJump / fanJump;
    if (worth < 0.3f || worth > 3) return;  // something else started or stopped
    fanFactor += kSlowest * (worth - fanFactor);
}

bool UseModel::sound() const {
    auto fine = [](const float* v, size_t n, float least) {
        return std::all_of(v, v + n, [&](float x) { return std::isfinite(x) && x >= least; });
    };
    return lastHour <= UINT32_MAX / 3600 && fine(miss, kPatterns, -1) && fine(lived, 24, 0) && fine(stood, 24, 0) &&
           fine(stoodHours, 24, 0) && fine(beamShare, 24, 0) && fine(fanShare, 24, 0) && fine(livedHours, 24, 0) &&
           fine(fanW, 11, 0) && fine(fanHours, 11, 0) && fine(&beamW, 1, 0) && fine(&beamHours, 1, 0) &&
           fine(&beamFor, 1, 0) && fine(&fanFor, 1, 0) && fine(&beamStretch, 1, 0) && fine(&fanStretch, 1, 0) &&
           fine(&fanFactor, 1, 0.1f);
}

UseModel::Ahead::Ahead(const UseModel& m, const UseNow& now) : m_(m), now_(now), empty_(m.quietest()) {
    living_ = m.livingNow();
    float scored = 0, sum = 0;
    int n = 0;
    for (float e : m.miss)
        if (e >= 0) scored += e, n++;
    for (size_t p = 0; p < kPatterns; p++)  // one never scored counts as a middling one
        weight_[p] = std::exp(-(m.miss[p] >= 0 ? m.miss[p] : n ? scored / float(n) : 0.0f) / kMissW), sum += weight_[p];
    for (float& w : weight_) w = sum > 0 ? w / sum : 1 / float(kPatterns);  // all of them far off: none is better
    // Just switched on: its usual watts, until it says.
    if (now_.beamOn && now_.beam <= 0) now_.beam = m.beamW;
    if (const auto s = size_t(now_.speed); now_.fanOn && m.fanHours[s] > 0) now_.fan = m.fanW[s];
    known_ = empty_ || now_.rest || (m.lastHour && m.dayAgo(m.lastHour + 1));
}

std::optional<float> UseModel::Ahead::pattern(int p, int hoursAhead, uint32_t hour, int hourOfDay) const {
    switch (p) {
        case yesterday: return m_.dayAgo(hour);
        case livedIn: return m_.livedHours[hourOfDay] >= 1 ? std::optional<float>(m_.lived[hourOfDay]) : std::nullopt;
        case asNow:  // speaks for 3 hours only: what happens after them is for the others
            return hoursAhead < 3 ? now_.rest : std::nullopt;
        default: return m_.stoodHours[hourOfDay] >= 0.5f ? m_.standing(hourOfDay) : empty_;
    }
}

UseModel::Ahead::Watts UseModel::Ahead::at(int hoursAhead, uint32_t hour, int hourOfDay) const {
    Watts w;
    float sum = 0;
    for (int p = 0; p < kPatterns; p++)
        if (const auto v = pattern(p, hoursAhead, hour, hourOfDay))
            w.rest += weight_[size_t(p)] * *v, sum += weight_[size_t(p)];
    if (sum > 0) w.rest /= sum;

    const float ahead = float(hoursAhead);
    if (now_.beamOn && ahead < stillOn(m_.beamStretch, m_.beamFor)) w.beam = now_.beam;
    else w.beam = living_ * m_.beamShare[hourOfDay] * m_.beamW;
    if (now_.fanOn && ahead < stillOn(m_.fanStretch, m_.fanFor)) {
        w.fan = now_.fan;
    } else {
        float watts = 0, hours = 0;
        for (size_t s = 1; s < std::size(m_.fanW); s++) watts += m_.fanW[s] * m_.fanHours[s], hours += m_.fanHours[s];
        w.fan = hours > 0 ? living_ * m_.fanShare[hourOfDay] * watts / hours : 0;
    }
    return w;
}

}  // namespace hub
