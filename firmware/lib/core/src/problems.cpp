#include "problems.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace hub {

const char* notifyLevelName(NotifyLevel l) {
    return l == NotifyLevel::timeSensitive ? "timeSensitive" : l == NotifyLevel::silent ? "silent" : "normal";
}

const char* changeTypeName(ProblemChange::Type t) {
    return t == ProblemChange::Type::cleared ? "cleared" : t == ProblemChange::Type::reminder ? "reminder" : "started";
}

// ---- Tracker

namespace {
// Flash is small (20 KB for everything saved), so of what the server hasn't heard is over, the newest. It works out the rest:
// what isn't on the list is over.
constexpr size_t kMaxOver = 12, kMaxHappened = 4;

uint32_t epochAt(int64_t up, const ProblemInputs& in) {
    return uint32_t(int64_t(in.epoch) - (int64_t(in.now) - up) / int64_t(kSecond));
}

std::string backToNormal(const ProblemKind& k) { return k.title + ": back to normal"; }
}  // namespace

void ProblemTracker::add(ProblemKind kind) {
    kinds_.push_back(std::move(kind));
    states_.emplace_back();
}

void ProblemTracker::begin(const std::string& boot, const std::string& saved) {
    boot_ = boot;
    over_.reserve(kMaxOver + 1), happened_.reserve(kMaxHappened + 1);  // all they'll ever need
    JsonDocument d;
    if (saved.empty() || deserializeJson(d, saved)) return;
    auto kindOf = [this](JsonVariantConst key) -> const ProblemKind* {
        for (const auto& k : kinds_)
            if (key == k.key) return &k;
        return nullptr;  // not in this version: the server ends it, as it's not on the list
    };
    for (JsonObjectConst o : d["on"].as<JsonArrayConst>()) {
        const ProblemKind* k = kindOf(o["key"]);
        if (!k) continue;
        On on;
        on.kind = k, on.id = o["id"] | "", on.text = o["text"] | "";
        on.since = o["since"] | 0u, on.reminded = o["reminded"] | 0, on.sent = o["sent"] | -1;
        on.sinceUp = -int64_t(k->remindEvery) * on.reminded;  // without the time, the next reminder counts from here
        states_[size_t(k - kinds_.data())].on = on;
    }
    auto readOver = [&](const char* name, std::vector<Over>& to) {
        for (JsonObjectConst o : d[name].as<JsonArrayConst>())
            if (const ProblemKind* k = kindOf(o["key"]))
                to.push_back({k, o["id"] | "", o["text"] | "", o["at"] | 0u, 0, o["server"] | false});
    };
    readOver("over", over_);
    readOver("happened", happened_);
}

std::string ProblemTracker::saved() const {
    JsonDocument d;
    d.to<JsonObject>();
    for (const auto& s : states_) {
        if (!s.on) continue;
        JsonObject o = d["on"].add<JsonObject>();
        o["key"] = s.on->kind->key, o["id"] = s.on->id, o["since"] = s.on->since;
        o["reminded"] = s.on->reminded, o["sent"] = s.on->sent, o["text"] = s.on->text;
    }
    auto writeOver = [&d](const char* name, const Over& x) {
        JsonObject o = d[name].add<JsonObject>();
        o["key"] = x.kind->key, o["id"] = x.id, o["text"] = x.text, o["server"] = x.server;
        if (x.at) o["at"] = x.at;
    };
    for (const auto& x : over_)
        if (x.server) writeOver("over", x);
    for (const auto& x : happened_) writeOver("happened", x);
    std::string out;
    serializeJson(d, out);
    return out;
}

/// Once the hub knows the time, what began without it gets its own.
void ProblemTracker::date(const ProblemInputs& in) {
    if (!in.epoch) return;
    for (auto& s : states_)
        if (s.on && !s.on->since) s.on->since = epochAt(s.on->sinceUp, in), dirty_ = true;
    for (auto& h : happened_)
        if (!h.at) h.at = epochAt(h.atUp, in), dirty_ = true;
}

void ProblemTracker::end(const On& on, std::string text, const ProblemInputs& in, std::vector<ProblemChange>& out) {
    const bool server = on.sent >= 0;
    if (text.empty()) text = backToNormal(*on.kind);
    out.push_back({ProblemChange::Type::cleared, on.kind, on.id, text, in.epoch, server});
    over_.push_back({on.kind, on.id, text, in.epoch, int64_t(in.now), server});
    if (over_.size() > kMaxOver) {  // what only a phone in range could still want goes first
        const auto own = std::find_if(over_.begin(), over_.end(), [](const Over& x) { return !x.server; });
        over_.erase(own == over_.end() ? over_.begin() : own);
    }
    changed();
}

std::vector<ProblemChange> ProblemTracker::update(const ProblemInputs& in) {
    std::vector<ProblemChange> out;
    date(in);
    for (size_t i = 0; i < kinds_.size(); i++) {
        const ProblemKind& k = kinds_[i];
        State& s = states_[i];
        Check c = k.detect ? k.detect(in, s.on.has_value()) : Check{};  // always asked, so its memory stays current
        const bool test = s.forced.has_value();
        if (test) {
            c = {*s.forced, k.example.empty() ? k.title + ": test" : k.example,
                 k.exampleClear.empty() ? k.title + ": test cleared" : k.exampleClear};
            if (k.instant) s.forced.reset();  // once
        } else if (!c.known) {
            if (!s.on) continue;
            c.active = !s.on->test, c.text = s.on->text;  // as it was; a test that was let go is over
        }
        if (k.instant) {
            if (!c.active) continue;
            const std::string id = boot_ + "." + std::to_string(nextEpisode_++);
            out.push_back({ProblemChange::Type::started, &k, id, c.text, in.epoch});
            happened_.push_back({&k, id, c.text, in.epoch, int64_t(in.now), false});
            if (happened_.size() > kMaxHappened) happened_.erase(happened_.begin());
            changed();
        } else if (c.active && !s.on) {
            On on;
            on.kind = &k, on.id = boot_ + "." + std::to_string(nextEpisode_++), on.text = c.text, on.test = test;
            on.sinceUp = int64_t(in.now), on.since = in.epoch;
            out.push_back({ProblemChange::Type::started, &k, on.id, c.text, in.epoch});
            s.on = std::move(on);
            changed();
        } else if (c.active) {
            On& on = *s.on;
            on.text = c.text;
            if (!k.remindEvery) continue;
            // From when it began, so a restart changes nothing. After a long time off it's one reminder, not each it missed.
            const int64_t forMs =
                in.epoch && on.since ? (int64_t(in.epoch) - on.since) * int64_t(kSecond) : int64_t(in.now) - on.sinceUp;
            const int due = int(forMs / int64_t(k.remindEvery));
            if (due <= on.reminded) continue;
            on.reminded = due;
            out.push_back({ProblemChange::Type::reminder, &k, on.id, c.text, in.epoch});
            changed();
        } else if (s.on) {
            end(*s.on, c.clearText, in, out);
            s.on.reset();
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

std::vector<ProblemTracker::On> ProblemTracker::active() const {
    std::vector<On> out;
    for (const auto& s : states_)
        if (s.on) out.push_back(*s.on);
    return out;
}

// ---- For the server

void ProblemTracker::list(JsonObject out, uint32_t epoch, const std::function<std::string(uint32_t)>& timeOfDay) const {
    auto words = [&](JsonObject o, const ProblemKind& k, const std::string& id, const std::string& text, uint32_t at,
                     bool sentBefore) {
        o["id"] = id, o["key"] = k.key, o["title"] = k.title, o["tap"] = k.tap;
        o["level"] = notifyLevelName(k.level), o["text"] = text;
        if (!sentBefore && at && epoch > at + kLateAfterS) o["late"] = timeOfDay(at);
    };
    JsonArray on = out["on"].to<JsonArray>(), over = out["over"].to<JsonArray>(),
              happened = out["happened"].to<JsonArray>();
    for (const auto& s : states_) {
        if (!s.on) continue;
        JsonObject o = on.add<JsonObject>();
        words(o, *s.on->kind, s.on->id, s.on->text, s.on->since, s.on->sent >= 0);
        o["since"] = s.on->since, o["reminded"] = s.on->reminded;
    }
    for (const auto& x : over_) {
        if (!x.server) continue;  // it never heard of it
        JsonObject o = over.add<JsonObject>();
        o["id"] = x.id, o["text"] = x.text;
    }
    for (const auto& x : happened_) {
        JsonObject o = happened.add<JsonObject>();
        words(o, *x.kind, x.id, x.text, x.at, x.server);
        o["at"] = x.at;
    }
}

void ProblemTracker::sent() {
    for (auto& s : states_)
        if (s.on && s.on->sent != s.on->reminded) s.on->sent = s.on->reminded, dirty_ = true;
    for (auto& h : happened_)
        if (!h.server) h.server = dirty_ = true;
}

void ProblemTracker::had(const std::vector<std::string>& ids) {
    for (auto* list : {&over_, &happened_}) {
        const auto gone = std::remove_if(list->begin(), list->end(), [&ids](const Over& x) {
            return x.server && std::find(ids.begin(), ids.end(), x.id) != ids.end();
        });
        if (gone != list->end()) list->erase(gone, list->end()), dirty_ = true;
    }
}

// ---- For a phone in range

bool ProblemTracker::knows(const std::string& id) const {
    auto is = [&id](const Over& x) { return x.id == id; };
    return std::any_of(states_.begin(), states_.end(), [&id](const State& s) { return s.on && s.on->id == id; }) ||
           std::any_of(over_.begin(), over_.end(), is) || std::any_of(happened_.begin(), happened_.end(), is);
}

std::vector<ProblemChange> ProblemTracker::forPhone(ShownById& shown, bool serverUp) const {
    std::vector<ProblemChange> out;
    using Type = ProblemChange::Type;
    if (!serverUp) {
        for (const auto& s : states_) {
            if (!s.on || s.on->sent >= s.on->reminded) continue;  // the server has it, and sends it
            const auto was = shown.find(s.on->id);
            if (was != shown.end() && was->second.reminded >= s.on->reminded) continue;
            const bool first = was == shown.end() && s.on->sent < 0;
            out.push_back({first ? Type::started : Type::reminder, s.on->kind, s.on->id, s.on->text, s.on->since});
            shown[s.on->id] = {s.on->reminded, false};
        }
        for (const auto& h : happened_)
            if (!h.server && shown.emplace(h.id, Shown{}).second)
                out.push_back({Type::started, h.kind, h.id, h.text, h.at});
    }
    for (const auto& x : over_) {
        if (x.server && serverUp) continue;
        const auto was = shown.find(x.id);
        if (was == shown.end() ? !x.server : was->second.cleared)
            continue;  // it never heard of it, or of its end already
        out.push_back({Type::cleared, x.kind, x.id, x.text, x.at});
        shown[x.id].cleared = true;
    }
    for (auto it = shown.begin(); it != shown.end();) it = knows(it->first) ? std::next(it) : shown.erase(it);
    return out;
}

// ---- Building blocks

Detector threshold(Reading value, bool below, double on, double off, Millis forMs, Words text, Words clearText) {
    auto since = std::make_shared<std::optional<Millis>>();  // how long it's been past `on`
    return [=, value = std::move(value), text = std::move(text), clearText = std::move(clearText)](
               const ProblemInputs& in, bool isOn) -> Check {
        const std::optional<double> v = value(in);
        if (!v) return {false, "", "", false};
        if (isOn) {
            since->reset();
            if (below ? *v >= off : *v <= off) return {false, "", clearText(*v)};
            return {true, text(*v), ""};
        }
        if (!(below ? *v < on : *v > on)) return since->reset(), Check{};
        if (!*since) *since = in.now;
        if (in.now - **since < forMs) return {};
        return {true, text(*v), ""};
    };
}

Detector silentFor(std::function<Millis(const ProblemInputs&)> heardAt, Millis after, std::string text,
                   std::string clearText) {
    return [after, heardAt = std::move(heardAt), text = std::move(text), clearText = std::move(clearText)](
               const ProblemInputs& in, bool) -> Check {
        const Millis at = heardAt(in);
        if (!at) return {false, "", "", false};  // not since the hub started
        return {in.now >= at && in.now - at >= after, text, clearText};
    };
}

Detector whenever(std::function<bool(const ProblemInputs&)> heard,
                  std::function<std::optional<std::string>(const ProblemInputs&)> when, std::string clearText) {
    return [heard = std::move(heard), when = std::move(when), clearText = std::move(clearText)](const ProblemInputs& in,
                                                                                                bool) -> Check {
        if (!heard(in)) return {false, "", "", false};
        if (auto t = when(in)) return {true, *t, ""};
        return {false, "", clearText};
    };
}

Detector once(bool happened, std::string text) {
    auto asked = std::make_shared<bool>(false);
    return [happened, asked, text = std::move(text)](const ProblemInputs&, bool) -> Check {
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

std::optional<bool> knownThroughout(const HistoryView& h, uint8_t Sample::* field, int32_t windowMin,
                                    int32_t maxGapMin) {
    int32_t lastKnownAgo = 0, oldestAgo = 0;  // "now" counts as the start: the newest known reading must be recent
    bool any = false;
    Sample s;
    for (size_t i = 0; i < h.count && h.at(i, s); i++) {
        oldestAgo = h.nowUpMin - s.upMin;
        if (oldestAgo > windowMin) break;
        if (s.*field == 0xFF) continue;
        if (oldestAgo - lastKnownAgo > maxGapMin) return false;
        lastKnownAgo = oldestAgo, any = true;
    }
    if (std::min(oldestAgo, windowMin) - lastKnownAgo > maxGapMin) return false;
    if (any && windowMin - lastKnownAgo <= maxGapMin) return true;
    return std::nullopt;
}

}  // namespace hub
