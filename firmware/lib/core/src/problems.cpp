#include "problems.h"

#include <algorithm>
#include <utility>

namespace hub {

const char* notifyLevelName(NotifyLevel l) {
    return l == NotifyLevel::timeSensitive ? "timeSensitive" : l == NotifyLevel::silent ? "silent" : "normal";
}

const char* changeTypeName(ProblemChange::Type t) {
    return t == ProblemChange::Type::cleared ? "cleared" : t == ProblemChange::Type::reminder ? "reminder" : "started";
}

// ---- Tracker

void ProblemTracker::add(ProblemKind kind) {
    kinds_.push_back(std::move(kind));
    states_.emplace_back();
}

std::vector<ProblemChange> ProblemTracker::update(const ProblemInputs& in) {
    std::vector<ProblemChange> out;
    for (size_t i = 0; i < kinds_.size(); i++) {
        const ProblemKind& k = kinds_[i];
        State& s = states_[i];
        Check c = k.detect ? k.detect(in) : Check{};  // always asked, so its memory stays current
        if (s.forced) {
            c.active = *s.forced;
            c.text = k.example.empty() ? k.title + ": test" : k.example;
            c.clearText = k.exampleClear.empty() ? k.title + ": test cleared" : k.exampleClear;
        }
        if (c.active && !s.active) {
            const uint32_t episode = nextEpisode_++;
            out.push_back({ProblemChange::Type::started, &k, episode, c.text, in.now});
            if (k.instant) continue;  // over as soon as it happened: nothing to clear
            s.active = true, s.episode = episode, s.since = s.notifiedAt = in.now, s.text = c.text;
        } else if (c.active && s.active) {
            s.text = c.text;
            if (k.remindEvery && in.now - s.notifiedAt >= k.remindEvery) {
                s.notifiedAt = in.now;
                out.push_back({ProblemChange::Type::reminder, &k, s.episode, c.text, in.now});
            }
        } else if (!c.active && s.active) {
            s.active = false;
            out.push_back({ProblemChange::Type::cleared, &k, s.episode,
                           c.clearText.empty() ? k.title + ": back to normal" : c.clearText, in.now});
        }
    }
    return out;
}

bool ProblemTracker::force(const std::string& key, bool active) {
    for (size_t i = 0; i < kinds_.size(); i++)
        if (kinds_[i].key == key) return states_[i].forced = active, true;
    return false;
}

bool ProblemTracker::release(const std::string& key) {
    for (size_t i = 0; i < kinds_.size(); i++)
        if (kinds_[i].key == key) return states_[i].forced.reset(), true;
    return false;
}

std::vector<ProblemTracker::Active> ProblemTracker::active() const {
    std::vector<Active> out;
    for (size_t i = 0; i < kinds_.size(); i++)
        if (states_[i].active) out.push_back({&kinds_[i], states_[i].episode, states_[i].since, states_[i].text});
    return out;
}

std::vector<bool> catchUp(const std::vector<Unsent>& unsent) {
    std::vector<uint32_t> started, over;
    for (const auto& u : unsent) {
        if (u.type == ProblemChange::Type::started) started.push_back(u.episode);
        if (u.type == ProblemChange::Type::cleared &&
            std::find(started.begin(), started.end(), u.episode) != started.end())
            over.push_back(u.episode);
    }
    std::vector<bool> send;
    send.reserve(unsent.size());
    for (const auto& u : unsent) send.push_back(std::find(over.begin(), over.end(), u.episode) == over.end());
    return send;
}

// ---- Building blocks

Detector threshold(Reading value, bool below, double on, double off, Millis forMs, Words text, Words clearText) {
    struct Memory {
        bool active = false, holding = false;
        Millis since = 0;
        std::string text;
    };
    auto m = std::make_shared<Memory>();
    return [=, value = std::move(value), text = std::move(text),
            clearText = std::move(clearText)](const ProblemInputs& in) -> Check {
        const std::optional<double> v = value(in);
        if (!v) return {m->active, m->text, ""};  // not known right now: nothing changes
        const bool past = below ? *v < on : *v > on;
        const bool back = below ? *v >= off : *v <= off;
        if (m->active) {
            if (back) return m->active = m->holding = false, Check{false, "", clearText(*v)};
            return {true, m->text = text(*v), ""};
        }
        if (!past) return m->holding = false, Check{};
        if (!m->holding) m->holding = true, m->since = in.now;
        if (in.now - m->since < forMs) return {};
        m->active = true;
        return {true, m->text = text(*v), ""};
    };
}

Detector silentFor(std::function<Millis(const ProblemInputs&)> heardAt, Millis after, std::string text,
                   std::string clearText) {
    return [after, heardAt = std::move(heardAt), text = std::move(text),
            clearText = std::move(clearText)](const ProblemInputs& in) -> Check {
        const Millis at = heardAt(in);
        const bool silent = at && in.now >= at && in.now - at >= after;  // never heard: not "silent"
        return {silent, text, clearText};
    };
}

Detector whenever(std::function<std::optional<std::string>(const ProblemInputs&)> when, std::string clearText) {
    return [when = std::move(when), clearText = std::move(clearText)](const ProblemInputs& in) -> Check {
        if (auto t = when(in)) return {true, *t, ""};
        return {false, "", clearText};
    };
}

Detector once(bool happened, std::string text) {
    auto asked = std::make_shared<bool>(false);
    return [happened, asked, text = std::move(text)](const ProblemInputs&) -> Check {
        if (*asked) return {};
        *asked = true;
        return {happened, text, ""};
    };
}

std::optional<int16_t> bestOver(const HistoryView& h, int16_t Sample::* field, int32_t windowMin) {
    std::optional<int16_t> best;
    int32_t oldestAgo = -1;
    Sample s;
    for (size_t i = 0; i < h.count && h.at(i, s); i++) {
        const int32_t ago = h.nowUpMin - s.upMin;
        if (ago > windowMin) break;
        oldestAgo = ago;
        const int16_t v = s.*field;
        if (v != kUnknown && (!best || v > *best)) best = v;
    }
    constexpr int32_t kSlackMin = 10;  // the history reaches back far enough (to within a few minutes)
    if (oldestAgo < windowMin - kSlackMin) return std::nullopt;
    return best;
}

bool knownThroughout(const HistoryView& h, uint8_t Sample::* field, int32_t windowMin, int32_t maxGapMin) {
    int32_t lastKnownAgo = 0;  // "now" counts as the start: the newest known reading must be recent
    bool any = false;
    Sample s;
    for (size_t i = 0; i < h.count && h.at(i, s); i++) {
        const int32_t ago = h.nowUpMin - s.upMin;
        if (ago > windowMin) break;
        if (s.*field == 0xFF) continue;
        if (ago - lastKnownAgo > maxGapMin) return false;
        lastKnownAgo = ago, any = true;
    }
    return any && windowMin - lastKnownAgo <= maxGapMin;
}

}  // namespace hub
