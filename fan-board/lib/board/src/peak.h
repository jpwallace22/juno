#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>

namespace board {

/// The highest reading of the last few seconds, so one lost report doesn't lose it: the lid's motor peaks for
/// about a second as it reaches its end.
class Peak {
public:
    void add(int reading, uint32_t ms) {
        const uint32_t slot = ms / kSlotMs;
        if (!last_ || slot - *last_ >= kSlots) {
            for (auto& s : slots_) s.reset();
        } else {
            for (uint32_t s = *last_ + 1; s <= slot; s++) slots_[s % kSlots].reset();
        }
        last_ = slot;
        auto& now = slots_[slot % kSlots];
        now = std::max(now.value_or(reading), reading);
    }
    int highest() const {
        std::optional<int> h;
        for (const auto& s : slots_)
            if (s) h = std::max(h.value_or(*s), *s);
        return h.value_or(0);
    }

private:
    static constexpr uint32_t kSlotMs = 500, kSlots = 6;
    std::optional<int> slots_[kSlots];
    std::optional<uint32_t> last_;
};

}  // namespace board
