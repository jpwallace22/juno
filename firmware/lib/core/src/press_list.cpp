#include "press_list.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace hub {

std::string pressId(const std::string& id) {
    std::string out;
    for (const char c : id)
        if (std::isalnum(uint8_t(c)) && out.size() < 12) out += char(std::tolower(uint8_t(c)));
    return out;
}

void PressList::end(Press& p, St st, const std::string& why) {
    p.st = st, p.why = why, p.left = 0;
    ended_.push_back(p);
    version_++;
}

void PressList::add(Press p) {
    list_.push_back(std::move(p));
    version_++;
    while (list_.size() > kKept) {  // one that's under way is never dropped
        const auto old = std::find_if(list_.begin(), list_.end(), [](const Press& x) { return x.st != St::working; });
        if (old == list_.end()) return;
        from_ = std::max(from_, old->taken);
        list_.erase(old);
    }
}

void PressList::take(const std::string& id, Dev dev, uint8_t parts, uint8_t over, Millis now) {
    for (Press& p : list_) {
        if (p.st != St::working || p.dev != dev || !(p.left & over)) continue;
        p.left &= uint8_t(~over);
        if (!p.left) end(p, p.some ? St::done : St::overtaken);
    }
    add({pressId(id), dev, St::working, "", now, parts, false});
}

void PressList::refuse(const std::string& id, Dev dev, const std::string& why, Millis now) {
    Press p{pressId(id), dev, St::working, "", now, 0, false};
    end(p, St::refused, why);
    add(p);
}

void PressList::met(Dev dev, uint8_t parts) {
    for (Press& p : list_) {
        if (p.st != St::working || p.dev != dev || !(p.left & parts)) continue;
        p.left &= uint8_t(~parts), p.some = true;
        if (!p.left) end(p, St::done);
    }
}

void PressList::failed(Dev dev, uint8_t parts, const std::string& why) {
    for (Press& p : list_)
        if (p.st == St::working && p.dev == dev && p.left & parts) end(p, St::failed, why);
}

std::optional<PressList::Press> PressList::find(const std::string& id) const {
    const std::string want = pressId(id);
    for (auto p = list_.rbegin(); p != list_.rend(); ++p)
        if (p->id == want) return *p;
    return std::nullopt;
}

bool PressList::working(Dev dev) const {
    return std::any_of(list_.begin(), list_.end(),
                       [dev](const Press& p) { return p.st == St::working && p.dev == dev; });
}

std::vector<PressList::Press> PressList::ended() { return std::exchange(ended_, {}); }

}  // namespace hub
