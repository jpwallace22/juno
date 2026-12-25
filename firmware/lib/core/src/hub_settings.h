#pragma once
#include <cstdint>
#include <optional>
#include <string>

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
namespace hub {

class SettingsStore {
public:
    /// Loads a stored copy (from flash), whatever its version.
    void load(const std::string& json);
    /// From the server: replaces everything if its `v` is newer than ours. True if it did.
    bool fromServer(const std::string& json);
    /// An edit (Juno, the console): the fields given replace ours (`t` and `v` are ignored), and the
    /// version goes up by one. False if `json` isn't an object.
    bool edit(const std::string& json);

    uint32_t version() const { return v_; }
    const std::string& json() const { return json_; }  // the whole object, with `v`

    double propaneFullMM(double fallback) const;  // fallback if unset or not a positive number
    std::string propaneSensor() const;            // "" if unset
    std::string tz() const;                       // "" if unset
    bool keep() const;                            // true unless switched off
    int screenSleepMin() const;                   // 0: never
    std::optional<Tilt> level() const;            // unset until "tilt zero"

private:
    std::string json_ = "{\"v\":0}";
    uint32_t v_ = 0;
};

}  // namespace hub
