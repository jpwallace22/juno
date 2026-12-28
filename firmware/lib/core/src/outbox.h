#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core_time.h"

/// What the hub still has to send one app over Bluetooth, and what goes next (docs/MESSAGES.md, "Over Bluetooth"). The
/// radio takes chunks only as fast as the phone does, so nothing here waits: ble_link sends one whenever there's room.
/// Plain C++, tested natively.
namespace hub {

class Outbox {
public:
    /// In the order they go. The first four are kept as written; the rest are only noted, and written when their turn
    /// comes, so they're always the newest however slow the phone is.
    enum class What : uint8_t { reply, answer, leveling, problems, snapshot, settings, day, kinds };
    using Chunks = std::vector<std::vector<uint8_t>>;

    /// One that's written: `reply` (a welcome or a refusal), `answer` (to a command) or `problems`. None is dropped.
    /// `leveling` replaces the one before.
    void add(What what, std::string json) {
        auto& q = written_[size_t(what)];
        if (what == What::leveling) q.clear();
        q.push_back(std::move(json));
    }
    /// One that's written when its turn comes.
    void want(What what) { wanted_[size_t(what)] = true; }
    size_t waiting(What what) const {
        const size_t i = size_t(what);
        return (i < kWritten ? written_[i].size() : size_t(wanted_[i])) + (sending_ == what ? 1 : 0);
    }

    /// A message has begun. It's finished before any other: the app drops half a message when another begins.
    bool sending() const { return sending_.has_value(); }
    struct Next {
        What what;
        std::string json;  // empty: write it now
    };
    /// Takes the next message, for begin(). Nothing while one is being sent, or when nothing is owed.
    std::optional<Next> next() {
        if (sending()) return std::nullopt;
        for (size_t i = 0; i < kKinds; i++) {
            if (i < kWritten && !written_[i].empty()) {
                Next n{What(i), std::move(written_[i].front())};
                written_[i].pop_front();
                return n;
            }
            if (wanted_[i]) return wanted_[i] = false, Next{What(i), ""};
        }
        return std::nullopt;
    }
    void begin(What what, Chunks chunks, Millis now) {
        if (chunks.empty()) return;
        sending_ = what, chunks_ = std::move(chunks), at_ = 0;
        begunAt_ = tookAt_ = now;
    }
    /// The chunk to send, while sending().
    const std::vector<uint8_t>& chunk() const { return chunks_[at_]; }
    /// It went. The message it finished, if it was the last.
    std::optional<What> took(Millis now) {
        tookAt_ = now;
        if (++at_ < chunks_.size()) return std::nullopt;
        chunks_.clear();
        longest_ = std::max(longest_, now - begunAt_);
        return std::exchange(sending_, std::nullopt);
    }

    /// How long the phone has taken nothing, with something to send it.
    Millis stuckFor(Millis now) const { return sending() ? now - tookAt_ : 0; }
    /// Starts that again: something else was in its way.
    void unstick(Millis now) { tookAt_ = now; }
    /// The longest a message took, first chunk to last.
    Millis longest() const { return longest_; }

private:
    static constexpr size_t kWritten = 4, kKinds = 8;
    std::deque<std::string> written_[kWritten];
    bool wanted_[kKinds] = {};
    std::optional<What> sending_;
    Chunks chunks_;
    size_t at_ = 0;
    Millis begunAt_ = 0, tookAt_ = 0, longest_ = 0;
};

}  // namespace hub
