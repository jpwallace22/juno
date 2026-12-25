#pragma once
#include <array>
#include <cstddef>
#include <optional>

#include "fanlink.h"

/// What happened to the board, kept until the hub is there to log it. Only the last few: when full, the oldest go and
/// the count of them is told. Tested in test/test_notes.
namespace board {

class Notes {
public:
    static constexpr size_t kKept = 8;

    void add(fanlink::Note::What what, int32_t value, uint32_t nowMs) {
        if (count_ == kKept) first_ = (first_ + 1) % kKept, count_--, lost_++;
        kept_[(first_ + count_++) % kKept] = {what, value, nowMs};
    }

    /// The oldest one to tell, with how long ago it was; it stays until told().
    std::optional<fanlink::Note> next(uint32_t nowMs) const {
        if (lost_) return fanlink::Note{fanlink::Note::What::lost, int32_t(lost_), 0};
        if (!count_) return std::nullopt;
        const Kept& k = kept_[first_];
        return fanlink::Note{k.what, k.value, (nowMs - k.atMs) / 1000};
    }
    void told() {
        if (lost_) lost_ = 0;
        else if (count_) first_ = (first_ + 1) % kKept, count_--;
    }

private:
    struct Kept {
        fanlink::Note::What what{};
        int32_t value{};
        uint32_t atMs{};
    };
    std::array<Kept, kKept> kept_{};
    size_t first_ = 0, count_ = 0;
    uint32_t lost_ = 0;
};

}  // namespace board
