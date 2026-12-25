#include "fan_saved.h"

#include <ArduinoJson.h>

#include <cstdlib>

namespace hub::fan {

namespace {
bool movesUnseen(Button b) { return b == Button::power || b == Button::lid || b == Button::direction; }
}  // namespace

std::string toJson(const Saved& s, uint32_t epoch) {
    JsonDocument d;
    d["auto"] = s.autoOn, d["run"] = s.running, d["lid"] = s.lidOpen, d["out"] = s.airOut;
    d["speed"] = s.speed, d["last"] = s.lastSpeed, d["want"] = s.wantedTemp;
    if (s.fanTemp) d["temp"] = *s.fanTemp;
    d["timer"] = s.timerLeftS, d["num"] = s.lastNumber, d["press"] = uint8_t(s.inFlight), d["ahead"] = uint8_t(s.ahead),
    d["boot"] = s.boot;
    if (s.calibration.done()) {
        d["calV"] = s.calibration.volts;
        for (int i = 1; i <= 10; i++) d["calA"].add(s.calibration.amps[i]);
    }
    d["at"] = epoch;
    std::string out;
    serializeJson(d, out);
    return out;
}

std::optional<Restored> fromJson(const std::string& json) {
    JsonDocument d;
    if (deserializeJson(d, json) || !d.is<JsonObject>()) return std::nullopt;
    Restored r;
    Saved& s = r.saved;
    s.autoOn = d["auto"] | false, s.running = d["run"] | false;
    s.lidOpen = d["lid"] | false, s.airOut = d["out"] | true;
    s.speed = d["speed"] | s.speed, s.lastSpeed = d["last"] | s.lastSpeed, s.wantedTemp = d["want"] | s.wantedTemp;
    if (d["temp"].is<int>()) s.fanTemp = d["temp"].as<int>();
    s.timerLeftS = d["timer"] | 0, s.lastNumber = d["num"] | 0u, s.boot = d["boot"] | 0u;
    const int press = d["press"] | 0;
    if (press > 0 && press <= int(Button::lid)) s.inFlight = Button(press);
    const int ahead = d["ahead"] | 0;
    if (ahead > 0 && ahead <= int(Button::lid)) s.ahead = Button(ahead);
    const JsonArrayConst amps = d["calA"];
    if (d["calV"].is<double>() && amps.size() == 10) {
        s.calibration.volts = d["calV"];
        for (int i = 1; i <= 10; i++) s.calibration.amps[i] = amps[i - 1];
    }
    r.epoch = d["at"] | 0u;
    return r;
}

bool saveAtOnce(const Saved& a, const Saved& b) {
    return a.autoOn != b.autoOn || a.running != b.running || a.lidOpen != b.lidOpen || a.airOut != b.airOut ||
           a.boot != b.boot || (movesUnseen(b.inFlight) && a.inFlight != b.inFlight);
}

bool worthSaving(const Saved& a, const Saved& b) {
    return saveAtOnce(a, b) || (!b.autoOn && a.speed != b.speed) || a.lastSpeed != b.lastSpeed ||
           a.wantedTemp != b.wantedTemp || a.fanTemp != b.fanTemp || a.lastNumber != b.lastNumber ||
           a.inFlight != b.inFlight || (a.timerLeftS > 0) != (b.timerLeftS > 0) || b.timerLeftS > a.timerLeftS ||
           a.calibration.volts != b.calibration.volts || a.calibration.amps != b.calibration.amps;
}

}  // namespace hub::fan
