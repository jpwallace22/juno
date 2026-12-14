#pragma once
#include <cstdint>
#include <string>

/// The hub's settings (docs/HUB-FIRST.md §3.6): one JSON object with a version `v`. The hub owns
/// them; fields it doesn't know are kept and passed on. Plain C++ (ArduinoJson), tested natively.
///   propaneSensor  string   which Mopeka sensor is the tank (its 6-hex-digit ID)
///   propaneFullMM  number   level of a full tank, mm (from "set as full")
///   tz             string   POSIX timezone
///   rules          object   alert rules (applied in a later phase)
///   alertsReadAt   number   Unix s: alerts up to here are read (Juno's "mark read")
///   alertsClearedAt number  Unix s: alerts up to here are cleared (hidden)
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
    double number(const char* key, double fallback) const;  // any numeric field (e.g. alertsReadAt)

private:
    std::string json_ = "{\"v\":0}";
    uint32_t v_ = 0;
};

}  // namespace hub
