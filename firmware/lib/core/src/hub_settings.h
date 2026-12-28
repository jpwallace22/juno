#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "core_time.h"
#include "van_state.h"

/// The hub's settings (docs/MESSAGES.md, "Settings"): one JSON object with a version `v`. The hub owns
/// them; fields it doesn't know are kept and passed on. Plain C++ (ArduinoJson), tested natively.
///   propaneSensor  string   which Mopeka sensor is the tank (its 6-hex-digit ID)
///   propaneFullMM  number   level of a full tank, mm (from "set as full")
///   level          [x,y,z]  the tilt sensor's reading when the van was level ("tilt zero"), g
///   keep           bool     keep the history, log and clock through a restart (default true; "keep off")
///   screenSleepMin number   minutes without a touch before the hub's screen goes dark (default 2; 0: never)
///   tz             string   POSIX timezone
///   notify         object   notification switches: a problem's key → false when switched off
///   times          object   when each was last changed, Unix seconds; a switch is "notify/<key>"; 0: without the time
///   timesV         number   the `v` that `times` belongs to: if it differs, an older version changed something since
namespace hub {

// Written twice, here and in server/src/settings.ts, and tested from the same test/fixtures/settings.json.

/// One copy from the hub's and the server's: for each setting the later change, and on a tie the hub's. Doing it again with
/// either changes nothing. `now`: Unix seconds, 0 if not known.
std::string combineSettings(const std::string& hub, const std::string& server, uint32_t now);
/// A copy with a change made to it. A whole `notify` map changes the switches that differ; `notifySet` the ones it names.
std::string editSettings(const std::string& from, const std::string& change, uint32_t now);

class SettingsStore {
public:
    /// Loads a stored copy (from flash), whatever its version.
    void load(const std::string& json);
    /// From the server. `timed`: it keeps the times, so the two copies are combined. If not, its copy replaces ours if its
    /// `v` is newer. True if ours changed.
    bool fromServer(const std::string& json, bool timed, uint32_t now);
    /// An edit (Juno, the console): the fields given replace ours (`t` and `v` are ignored), and the
    /// version goes up by one. `now`: Unix seconds, or 0 if the hub doesn't know the time, and `up` since it started.
    /// False if `json` isn't an object.
    bool edit(const std::string& json, uint32_t now, Millis up);
    /// The hub knows the time now: the edits it made without it since it started get theirs. True if there were any.
    bool dateEdits(const std::function<uint32_t(Millis up)>& epochAt);

    uint32_t version() const { return v_; }
    const std::string& json() const { return json_; }  // the whole object, with `v`

    double propaneFullMM(double fallback) const;  // fallback if unset or not a positive number
    std::string propaneSensor() const;            // "" if unset
    std::string tz() const;                       // "" if unset
    bool keep() const;                            // true unless switched off
    int screenSleepMin() const;                   // 0: never
    std::optional<Tilt> level() const;            // unset until "tilt zero"

private:
    void set(std::string json);

    std::string json_ = "{\"v\":0}";
    uint32_t v_ = 0;
    std::map<std::string, Millis> undated_;  // changed in this run without the time, and when
};

}  // namespace hub
