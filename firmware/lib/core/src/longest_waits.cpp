#include "longest_waits.h"

#include <algorithm>
#include <cstdio>

namespace hub {

void LongestWaits::add(Kind k, Millis waited, const char* what) {
    std::lock_guard<std::mutex> lock(mu_);
    Longest& l = longest_[size_t(k)];
    if (waited > l.ms) l = {waited, what};
}

std::string LongestWaits::words() const {
    auto ms = [&](Kind k) { return (unsigned long long)longest_[size_t(k)].ms; };
    const char* what = longest_[size_t(Kind::loop)].what;
    char buf[140];
    snprintf(buf, sizeof buf, "loop %llu ms%s%s%s, radio press %llu, reading %llu, turn %llu, press %llu",
             ms(Kind::loop), *what ? " (" : "", what, *what ? ")" : "", ms(Kind::radioPress), ms(Kind::radioReading),
             ms(Kind::turn), ms(Kind::press));
    return buf;
}

std::string LongestWaits::describe() const {
    std::lock_guard<std::mutex> lock(mu_);
    return words();
}

std::optional<std::string> LongestWaits::hourly(Millis now) {
    std::lock_guard<std::mutex> lock(mu_);
    if (now - since_ < kReportEvery) return std::nullopt;
    since_ = now;
    const bool worth =
        std::any_of(std::begin(longest_), std::end(longest_), [](const Longest& l) { return l.ms > kWorthALine; });
    const std::string line = worth ? words() : "";
    for (Longest& l : longest_) l = {};
    return worth ? std::optional(line) : std::nullopt;
}

void LoopTimer::end(Millis now) {
    if (now - partAt_ > slowestMs_) slowestMs_ = now - partAt_, slowest_ = part_;
}

void LoopTimer::pass(Millis now) {
    if (started_) {
        end(now);
        to_.add(LongestWaits::Kind::loop, now - passAt_, slowest_);
    }
    started_ = true;
    passAt_ = partAt_ = now, slowestMs_ = 0;
    part_ = slowest_ = "";
}

void LoopTimer::part(const char* name, Millis now) {
    end(now);
    part_ = name, partAt_ = now;
}

}  // namespace hub
