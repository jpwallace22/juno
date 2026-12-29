#include "press_messages.h"

namespace hub {

HeaterWant readHeaterCommand(JsonVariantConst o) {
    HeaterWant w;
    if (o["on"].is<bool>()) w.on = o["on"].as<bool>();
    if (o["thermostat"].is<bool>()) w.thermostat = o["thermostat"].as<bool>();
    if (o["temp"].is<int>()) w.temp = o["temp"] | 0;
    if (o["gear"].is<int>()) w.gear = o["gear"] | 0;
    if (w.on) w.thermostat = *w.on ? std::optional(w.thermostat.value_or(true)) : std::nullopt;
    return w;
}

void write(JsonObject o, const HeaterWant& w) {
    if (w.on) o["on"] = *w.on;
    if (w.thermostat) o["thermo"] = *w.thermostat;
    if (w.temp) o["set"] = *w.temp;
    if (w.gear) o["gear"] = *w.gear;
}

void write(JsonObject o, const PressList& l, Millis now, std::optional<int64_t> at) {
    o["up"] = now;
    if (at) o["at"] = *at;
    o["from"] = l.from();
    JsonArray list = o["list"].to<JsonArray>();
    for (const auto& p : l.all()) {
        JsonObject j = list.add<JsonObject>();
        j["id"] = p.id;
        j["dev"] = p.dev == PressList::Dev::heater ? "heater" : "fan";
        const char* names[] = {"working", "done", "failed", "overtaken", "refused"};
        j["st"] = names[size_t(p.st)];
        if (!p.why.empty()) j["why"] = p.why;
    }
}

}  // namespace hub
