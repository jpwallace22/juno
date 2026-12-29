#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>

#include "core_time.h"

/// How far another side's clock is from ours (docs/MESSAGES.md, "A press's time"): ask, and take the middle of the time the
/// answer took. That's wrong by at most half of it, so of the last few the quickest counts.
namespace hub {

class ClockOffset {
public:
    /// It answered `theirs` to what we asked at `asked`, both by our clock but the answer.
    void answered(Millis asked, int64_t theirs, Millis now) {
        if (now < asked || now - asked > kSlowest) return;
        last_.push_back({now - asked, theirs - int64_t(asked + (now - asked) / 2)});
        if (last_.size() > kKept) last_.pop_front();
    }
    bool known() const { return !last_.empty(); }
    /// A time by their clock, in ours; nothing if it isn't known.
    std::optional<Millis> ours(int64_t theirs) const {
        if (last_.empty()) return std::nullopt;
        return Millis(std::max<int64_t>(theirs - offset(), 0));
    }
    /// A time by ours, in theirs.
    std::optional<int64_t> theirs(Millis ours) const {
        return last_.empty() ? std::nullopt : std::optional(int64_t(ours) + offset());
    }

private:
    static constexpr Millis kSlowest = 2 * kSecond;
    static constexpr size_t kKept = 4;
    struct Sample {
        Millis took;
        int64_t offset;
    };
    std::deque<Sample> last_;

    int64_t offset() const {
        return std::min_element(last_.begin(), last_.end(),
                                [](const Sample& a, const Sample& b) { return a.took < b.took; })
            ->offset;
    }
};

}  // namespace hub
