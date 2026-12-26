#include "device_state.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "fan_page.h"

namespace hub {

using Look = DeviceState::Look;

namespace {
DeviceState say(Look look, std::string word, std::string line = "", std::string note = "") {
    DeviceState d;
    d.look = look, d.word = std::move(word), d.line = std::move(line), d.note = std::move(note);
    return d;
}

/// The problem takes the other lines' place: they'd say what isn't so. What's running still looks it.
DeviceState with(DeviceState d, const std::string& problem) {
    if (problem.empty()) return d;
    d.fault = true, d.note = problem, d.line.clear();
    d.note[0] = char(std::toupper(static_cast<unsigned char>(d.note[0])));
    return d;
}
}  // namespace

DeviceState heaterState(const juno::velit::Status& s, std::optional<bool> starting, const std::string& problem) {
    const std::string degrees = std::to_string(s.setTemp) + "°", how = s.thermostatMode ? "Thermostat" : "";
    const std::string target = s.thermostatMode ? "to " + degrees : "Manual";
    DeviceState d;
    if (starting) {
        d = *starting ? say(Look::waiting, "Starting…", target, how) : say(Look::waiting, "Stopping…");
    } else {
        switch (s.machineState) {
            case 0: d = say(Look::off, "Off"); break;
            case 1:
                d = say(Look::running, "Heating", target, how);
                if (!s.thermostatMode) d.bar = s.gear;
                d.barOf = 5;
                break;
            case 2: d = say(Look::waiting, "Cooling", "", "Shutting down"); break;
            case 3: d = say(Look::waiting, "Waiting", s.thermostatMode ? "set " + degrees : "Manual", how); break;
            case 4: d = say(Look::waiting, "Cleaning"); break;
            default: d = say(s.isOn() ? Look::waiting : Look::off, juno::velit::stateName(s.machineState)); break;
        }
    }
    return with(std::move(d), problem);
}

DeviceState fanState(const fan::View& v) {
    if (!v.known) return {};
    DeviceState d;
    switch (v.mode) {
        case fan::Mode::off: d = say(Look::off, "Off", "", v.lidOpen ? "Lid open" : "Lid closed"); break;
        case fan::Mode::vent: d = say(Look::off, "Vent", "", "Lid open, fan off"); break;
        default: {
            const bool automatic = v.mode == fan::Mode::automatic;
            const std::string line = automatic ? "Auto " + std::to_string(v.setTemp) + "°" : "Manual";
            const std::string watts = std::to_string(std::max(0L, std::lround(v.watts))) + " W";
            const std::string note = v.timerLeftS > 0          ? timerText(v.timerLeftS) + " left"
                                     : v.running && !v.lidOpen ? "Recirc"
                                                               : watts;
            d = say(v.running ? Look::running : Look::waiting, v.running ? "Running" : "Waiting", line, note);
            if (v.running) d.bar = v.speed;
        }
    }
    return with(std::move(d), v.note);
}

DeviceState spaceBeamState(const std::optional<juno::starlink::Summary>& s, bool lost, const std::string& problem) {
    using State = juno::starlink::State;
    if (!s && !lost) return {};
    const State now = s ? s->state : State::offline;
    const Look look = now == State::online ? Look::running : now == State::offline ? Look::off : Look::waiting;
    std::string ms;
    if (s && s->latencyMs && look != Look::off) ms = std::to_string(std::lround(*s->latencyMs)) + " ms";
    return with(say(look, juno::starlink::stateName(now), ms), problem);
}

}  // namespace hub
