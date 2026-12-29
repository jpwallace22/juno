#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <ArduinoJson.h>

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
    uint32_t epoch = 0;  // Unix seconds, 0 if the hub doesn't know the time
};

/// A detector's answer: is the problem happening, and the words for it (when it's happening, and when it
/// clears). Words come from the detector because they carry the reading ("Battery low: 24 %").
struct Check {
    bool active = false;
    std::string text;       // while active
    std::string clearText;  // the moment it clears
    bool known = true;      // false: nothing to judge by yet. The problem stays as it was
};

/// Looks at the van and says whether its problem is happening. `on`: whether it is by now, which only the tracker
/// remembers; a detector keeps no more than how long a condition has held.
using Detector = std::function<Check(const ProblemInputs&, bool on)>;

/// One kind of problem: a notification. `key` is stable (settings, the server's records, what's saved); the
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

/// Told this long after it happened, a problem says when it was.
inline constexpr uint32_t kLateAfterS = 10 * 60;

/// What just happened to a problem, for the log and the phone in range. `id` names one start-to-clear for good, through
/// restarts: "<hub start>.<episode>".
struct ProblemChange {
    enum class Type : uint8_t { started, cleared, reminder };
    Type type{};
    const ProblemKind* kind{};
    std::string id;
    std::string text;
    uint32_t at = 0;       // Unix seconds, 0 if not known
    bool toServer = true;  // cleared: the server had it. If not, it came and went while offline
};
const char* changeTypeName(ProblemChange::Type t);  // "started", "cleared", "reminder"

/// What one phone has been shown over Bluetooth, by problem.
struct Shown {
    int reminded = 0;
    bool cleared = false;
};
using ShownById = std::map<std::string, Shown>;

/// What's wrong now, and what the server and the phones still have to hear about it. It's all here, and it's saved, so a
/// restart or a power cut doesn't end a problem or start it again.
class ProblemTracker {
public:
    void add(ProblemKind kind);
    const std::vector<ProblemKind>& kinds() const { return kinds_; }

    /// Once, after the kinds: this start's id, and what was saved (empty: nothing).
    void begin(const std::string& boot, const std::string& saved);
    std::string saved() const;
    /// Whether that has changed since the last call.
    bool toSave() { return std::exchange(dirty_, false); }

    /// Asks every detector and returns what changed since the last call.
    std::vector<ProblemChange> update(const ProblemInputs& in);

    /// Testing on demand (console `problem raise|clear <key>`): holds a problem started or cleared
    /// whatever its detector says, until `release`. False if no such key.
    bool force(const std::string& key, bool active);
    bool release(const std::string& key);

    struct On {
        const ProblemKind* kind{};
        std::string id;
        int64_t sinceUp = 0;  // ms since the hub started; below 0: before that
        uint32_t since = 0;   // Unix seconds, 0 until the hub knows the time
        int reminded = 0;     // how often
        int sent = -1;        // to the server: -1 not yet, or how often it had reminded by then
        bool test = false;    // raised from the console
        std::string text;
    };
    std::vector<On> active() const;

    // ---- For the server (docs/MESSAGES.md, `problemsNow`)

    uint32_t version() const { return version_; }  // goes up when the list has something new to say
    /// The whole list. `timeOfDay`: words for a time, for what's sent long after it started.
    void list(JsonObject out, uint32_t epoch, const std::function<std::string(uint32_t)>& timeOfDay) const;
    void sent();                                    // it went out
    void had(const std::vector<std::string>& ids);  // the server has these, which are over

    // ---- For a phone in range

    /// What it hasn't been shown and should be; adds it to `shown`. The server's own part is left to it: with `serverUp`,
    /// only the end of what the server never heard of.
    std::vector<ProblemChange> forPhone(ShownById& shown, bool serverUp) const;
    bool knows(const std::string& id) const;

private:
    struct State {
        std::optional<On> on;
        std::optional<bool> forced;
    };
    struct Over {
        const ProblemKind* kind{};
        std::string id, text;
        uint32_t at = 0;  // `happened` only
        int64_t atUp = 0;
        bool server = false;  // `over`: the server had it on. `happened`: it was sent
    };
    void date(const ProblemInputs& in);
    void end(const On& on, std::string text, const ProblemInputs& in, std::vector<ProblemChange>& out);
    void changed() { version_++, dirty_ = true; }

    std::vector<ProblemKind> kinds_;
    std::vector<State> states_;
    std::vector<Over> over_, happened_;  // until the server has them; oldest first
    std::string boot_ = "0";
    uint32_t nextEpisode_ = 1, version_ = 0;
    bool dirty_ = false;
};

// ---- Building blocks for detectors.

/// A reading the detector watches; nullopt when it isn't known (the problem then stays as it is).
using Reading = std::function<std::optional<double>(const ProblemInputs&)>;
using Words = std::function<std::string(double)>;

/// Active once `value` has been past `on` for `forMs` (above it, or below it if `below`); clears once it's
/// back past `off` (the gap stops it flickering). `text` and `clearText` get the reading.
Detector threshold(Reading value, bool below, double on, double off, Millis forMs, Words text, Words clearText);

/// Active while a device hasn't been heard for `after` (only once it has been heard at all).
Detector silentFor(std::function<Millis(const ProblemInputs&)> heardAt, Millis after, std::string text,
                   std::string clearText);

/// Active whenever `when` says so, with its words (no delay): e.g. a heater fault. `heard`: whether there's anything to go
/// by since the hub started.
Detector whenever(std::function<bool(const ProblemInputs&)> heard,
                  std::function<std::optional<std::string>(const ProblemInputs&)> when, std::string clearText);

/// Active once, at the first check, if `happened`: e.g. "the hub restarted after a crash".
Detector once(bool happened, std::string text);

/// The highest a history field reached over the last `windowMin` minutes; nullopt if the history doesn't
/// reach that far back yet (or has no reading of it).
std::optional<int16_t> bestOver(const HistoryView& h, int16_t Sample::* field, int32_t windowMin);
/// Whether a history field was known every minute of the last `windowMin`, allowing gaps up to `maxGapMin`; nullopt if there's
/// no such gap, but the history doesn't reach that far back yet.
std::optional<bool> knownThroughout(const HistoryView& h, uint8_t Sample::* field, int32_t windowMin,
                                    int32_t maxGapMin);

}  // namespace hub
