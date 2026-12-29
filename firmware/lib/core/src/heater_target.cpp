#include "heater_target.h"

namespace hub {

namespace {
enum : size_t { power, mode, temp, gear };

int shown(size_t part, const juno::velit::Status& s) {
    switch (part) {
        case power: return s.isOn();
        case mode: return s.thermostatMode;
        case temp: return s.setTemp;
        default: return s.gear;
    }
}
/// The heater goes by it now. One it doesn't go by may not show in its status.
bool inEffect(size_t part, const juno::velit::Status& s) {
    return part < temp || (s.isOn() && s.thermostatMode == (part == temp));
}
}  // namespace

uint8_t HeaterTarget::partsOf(const HeaterWant& w) {
    return uint8_t((w.on ? kPower : 0) | (w.thermostat ? kMode : 0) | (w.temp ? kTemp : 0) | (w.gear ? kGear : 0));
}

void HeaterTarget::set(size_t part, int value) {
    auto& p = parts_[part];
    const bool doubt = p && p->value != value && (p->sentAt || p->doubt);
    p = Wanted{value, std::nullopt, doubt};
}

uint8_t HeaterTarget::ask(const HeaterWant& w) {
    uint8_t over = partsOf(w);
    if (w.on == false && modeFromStart_ && parts_[mode]) parts_[mode].reset(), over |= kMode;
    if (w.thermostat) modeFromStart_ = w.on.has_value(), set(mode, *w.thermostat);
    if (w.on) set(power, *w.on);
    if (w.temp) set(temp, *w.temp);
    if (w.gear) set(gear, *w.gear);
    return over;
}

HeaterWant HeaterTarget::want() const {
    HeaterWant w;
    const auto& [on, thermostat, degrees, level] = parts_;
    if (on) w.on = on->value != 0;
    if (thermostat) w.thermostat = thermostat->value != 0;
    if (degrees) w.temp = degrees->value;
    if (level) w.gear = level->value;
    return w;
}

std::optional<HeaterTarget::Frame> HeaterTarget::next() const {
    namespace velit = juno::velit;
    for (size_t i = 0; i < parts_.size(); i++) {
        const auto& p = parts_[i];
        if (!p) continue;
        if (p->sentAt) return std::nullopt;
        switch (i) {
            case power:
                if (!p->value) return Frame{kPower, velit::turnOff()};
                return Frame{uint8_t(kPower | kMode), velit::turnOn(want().thermostat.value_or(true))};
            case mode: return Frame{kMode, velit::setMode(p->value)};
            case temp: return Frame{kTemp, velit::setTemp(uint8_t(p->value))};
            default: return Frame{kGear, velit::setGear(uint8_t(p->value))};
        }
    }
    return std::nullopt;
}

void HeaterTarget::sent(uint8_t parts, Millis now) {
    for (size_t i = 0; i < parts_.size(); i++)
        if (auto& p = parts_[i]; p && parts & 1 << i) p->sentAt = now, p->doubt = false;
}

HeaterTarget::Settled HeaterTarget::read(const juno::velit::Status& s, Millis now) {
    Settled r;
    for (size_t i = 0; i < parts_.size(); i++) {
        auto& p = parts_[i];
        if (!p) continue;
        const bool shows = shown(i, s) == p->value && !p->doubt;
        const bool over = p->sentAt && now - p->sentAt.value_or(now) >= kTakesWithin;
        if (!shows && !over) continue;
        (shows || !inEffect(i, s) ? r.met : r.failed) |= uint8_t(1 << i);
        p.reset();
    }
    return r;
}

uint8_t HeaterTarget::drop() {
    const uint8_t all = partsOf(want());
    parts_ = {};
    return all;
}

}  // namespace hub
