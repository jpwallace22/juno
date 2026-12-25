#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core_time.h"
#include "dashboard.h"
#include "sample.h"
#include "van_state.h"

/// Problems: what's wrong in the van, each tracked from start to clear (docs/NOTIFICATIONS.md).
/// A notification is one entry in the catalogue (problem_catalog.h): a ProblemKind with a Detector built
/// from the building blocks below. The tracker turns detectors' answers into changes (started, cleared,
/// reminder) that the hub sends on; nothing downstream knows a problem by name. Plain C++, tested natively.
namespace hub {

/// How a notification interrupts (iOS interruption levels): Notification Centre only, sound and banner,
/// or through Focus.
enum class NotifyLevel : uint8_t { silent, normal, timeSensitive };
const char* notifyLevelName(NotifyLevel l);  // "silent", "normal", "timeSensitive"

/// The hub's recent history, for detectors that look back (sample.h). `at(0)` is the newest minute.
struct HistoryView {
    std::function<bool(size_t back, Sample& out)> at;
    size_t count = 0;
    int32_t nowUpMin = 0;
};

/// What every detector can see.
struct ProblemInputs {
    const VanState& v;
    Millis now{};
    PropaneTank tank;
    HistoryView history;
};

/// A detector's answer: is the problem happening, and the words for it (when it's happening, and when it
/// clears). Words come from the detector because they carry the reading ("Battery low: 24 %").
struct Check {
    bool active = false;
    std::string text;       // while active
    std::string clearText;  // the moment it clears
};

/// Looks at the van and says whether its problem is happening. Keeps whatever it needs to remember (how
/// long a condition has held) inside itself.
using Detector = std::function<Check(const ProblemInputs&)>;

/// One kind of problem: a notification. `key` is stable (settings, the server's ledger, episodes); the
/// rest can change freely.
struct ProblemKind {
    std::string key;    // "fridge-warm"
    std::string title;  // "Fridge" (the notification's title)
    std::string tap;    // what a tap opens: a device ("fridge", "battery", "hub")
    // Where its switch sits (Juno's and the hub screen's notification settings): a group (a device id,
    // which also picks its colour), the group's title, and the switch's own name within it.
    std::string group, groupTitle, name;  // "battery", "Battery", "Low"
    NotifyLevel level = NotifyLevel::normal;
    Millis remindEvery = 0;  // repeat while active (propane low: daily); 0 never
    bool instant = false;    // happens and is over (a crash): no clear
    Detector detect;
    // What it says, with made-up readings, for a test raised on demand (console `problem raise`): the
    // real wording, so a test shows exactly what the notification looks like.
    std::string example, exampleClear;
};

/// A change to report: a problem started, cleared, or is due a reminder. `episode` names one
/// start-to-clear (with the hub's boot id it's unique), so the same notification can be updated and
/// never sent twice.
struct ProblemChange {
    enum class Type : uint8_t { started, cleared, reminder };
    Type type{};
    const ProblemKind* kind{};
    uint32_t episode{};
    std::string text;
    Millis at{};
};
const char* changeTypeName(ProblemChange::Type t);  // "started", "cleared", "reminder"

class ProblemTracker {
public:
    void add(ProblemKind kind);
    const std::vector<ProblemKind>& kinds() const { return kinds_; }

    /// Asks every detector and returns what changed since the last call.
    std::vector<ProblemChange> update(const ProblemInputs& in);

    /// Testing on demand (console `problem raise|clear <key>`): holds a problem started or cleared
    /// whatever its detector says, until `release`. False if no such key.
    bool force(const std::string& key, bool active);
    bool release(const std::string& key);

    struct Active {
        const ProblemKind* kind{};
        uint32_t episode{};
        Millis since{};
        std::string text;
    };
    std::vector<Active> active() const;

private:
    struct State {
        bool active = false;
        uint32_t episode = 0;
        Millis since = 0, notifiedAt = 0;
        std::string text;
        std::optional<bool> forced;
    };
    std::vector<ProblemKind> kinds_;
    std::vector<State> states_;
    uint32_t nextEpisode_ = 1;
};

/// The offline catch-up rule (docs/NOTIFICATIONS.md): of the changes not yet sent (oldest first),
/// which to send. An episode that both started and cleared while unsent came and went: none of its
/// changes are sent (they're in the logs). Everything else goes.
struct Unsent {
    uint32_t episode;
    ProblemChange::Type type;
};
std::vector<bool> catchUp(const std::vector<Unsent>& unsent);

// ---- Building blocks for detectors. Each returns a Detector with its own memory.

/// A reading the detector watches; nullopt when it isn't known (the detector then keeps its state).
using Reading = std::function<std::optional<double>(const ProblemInputs&)>;
using Words = std::function<std::string(double)>;

/// Active once `value` has been past `on` for `forMs` (above it, or below it if `below`); clears once it's
/// back past `off` (the gap stops it flickering). `text` and `clearText` get the reading.
Detector threshold(Reading value, bool below, double on, double off, Millis forMs, Words text, Words clearText);

/// Active while a device hasn't been heard for `after` (only once it has been heard at all).
Detector silentFor(std::function<Millis(const ProblemInputs&)> heardAt, Millis after, std::string text,
                   std::string clearText);

/// Active whenever `when` says so, with its words (no delay): e.g. a heater fault.
Detector whenever(std::function<std::optional<std::string>(const ProblemInputs&)> when, std::string clearText);

/// Active once, at the first check, if `happened`: e.g. "the hub restarted after a crash".
Detector once(bool happened, std::string text);

/// The highest a history field reached over the last `windowMin` minutes; nullopt if the history doesn't
/// reach that far back yet (or has no reading of it).
std::optional<int16_t> bestOver(const HistoryView& h, int16_t Sample::* field, int32_t windowMin);
/// Whether a history field was known every minute of the last `windowMin`, allowing gaps up to `maxGapMin`.
bool knownThroughout(const HistoryView& h, uint8_t Sample::* field, int32_t windowMin, int32_t maxGapMin);

}  // namespace hub
