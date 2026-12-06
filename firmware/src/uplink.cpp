#include "uplink.h"

#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <esp_random.h>

#include <cmath>
#include <mutex>

#include "clock.h"
#include "console.h"
#include "history.h"
#include "net.h"
#include "ota.h"
#include <WiFi.h>
#include "rules.h"
#include "secrets.h"
#include "server_roots.h"
#include "state.h"
#include "uptime.h"

#ifdef HUB_TEST_BAD_SERVER  // rollback test build only: a server that can't be reached
#undef SERVER_HOST
#define SERVER_HOST "juno-hub-does-not-exist.invalid"
#endif

namespace hub::uplink {

namespace {
constexpr const char* kFirmware = "0.5.0";
constexpr Millis kBeatEvery = 15 * kMinute;
constexpr Millis kSnapEvery = 5 * kSecond;
constexpr size_t kRowsPerMessage = 60;
constexpr size_t kEventsPerPoll = 20;

WebSocketsClient ws;
CommandHandler handleCommand;
HealthExtras addHealth;
const char* reset = "?";
char boot[17];  // random per boot, so the server knows event ids restarted
bool started = false, open = false, welcomed = false, liveMode = false;
Millis lastBeat = 0, lastSnap = 0;

// Backfill progress (set by "welcome").
uint32_t histUpTo = 0;    // newest minute the server has
uint32_t eventsUpTo = 0;  // newest event id (this boot) the server has
bool backfillingHistory = false;

// Commands wait here until loop() can run them (a GATT visit blocks for seconds).
struct Pending {
    std::string id, heater;
};
std::vector<Pending> commands;

Preferences prefs;
uint32_t settingsVersion = 0;

void sendJson(JsonDocument& doc) {
    std::string out;
    serializeJson(doc, out);
    ws.sendTXT(out.c_str(), out.size());
}

// ---- Snapshot: one object per card, each with its age in seconds (null = never heard).

void addAge(JsonObject o, Millis at, Millis now) {
    if (at) o["age"] = ageS(at, now);
    else o["age"] = nullptr;
}

void buildSnapshot(JsonObject s) {
    const Millis now = nowMs();
    std::lock_guard<std::mutex> lock(stateMu);
    const VanState& v = state;
    if (v.battery) {
        JsonObject b = s["battery"].to<JsonObject>();
        b["soc"] = v.battery->socPercent;
        b["v"] = v.battery->volts;
        b["a"] = v.battery->amps;
        b["ah"] = v.battery->remainingAh;
        b["cap"] = v.battery->capacityAh;
        b["tC"] = v.battery->cellTempC;
        JsonArray cells = b["cells"].to<JsonArray>();
        for (int mv : v.battery->cellMillivolts) cells.add(mv);
        b["fault"] = v.battery->faultFlags;
        b["cycles"] = v.battery->cycles;
        b["health"] = v.battery->healthPercent;
        addAge(b, v.batteryAt, now);
    }
    if (v.solar) {
        JsonObject o = s["solar"].to<JsonObject>();
        if (v.solar->pvW) o["w"] = *v.solar->pvW;
        if (v.solar->chargeState) o["state"] = *v.solar->chargeState;
        if (v.solar->yieldWh) o["yieldWh"] = *v.solar->yieldWh;
        if (v.solar->volts) o["v"] = *v.solar->volts;
        if (v.solar->amps) o["a"] = *v.solar->amps;
        if (v.solar->error) o["err"] = *v.solar->error;
        if (v.solar->loadAmps) o["loadA"] = *v.solar->loadAmps;
        addAge(o, v.solarAt, now);
    }
    if (v.heater) {
        JsonObject h = s["heater"].to<JsonObject>();
        h["state"] = v.heater->machineState;
        h["on"] = v.heater->isOn();
        h["thermo"] = v.heater->thermostatMode;
        h["set"] = v.heater->setTemp;
        h["f"] = v.heater->fahrenheit;
        h["gear"] = v.heater->gear;
        h["fault"] = v.heater->fault;
        if (v.heaterSensors && v.heaterSensors->roomTemp) h["room"] = *v.heaterSensors->roomTemp;
        if (v.heaterSensors && v.heaterSensors->supplyVolts) h["v"] = *v.heaterSensors->supplyVolts;
        if (v.heaterSensors && v.heaterSensors->altitude) h["alt"] = *v.heaterSensors->altitude;
        addAge(h, v.heaterAt, now);
    }
    if (v.propane) {
        JsonObject p = s["propane"].to<JsonObject>();
        if (v.propaneTrustedMM) p["mm"] = *v.propaneTrustedMM;
        p["q"] = v.propane->quality;
        p["tC"] = v.propane->temperatureC;
        p["batV"] = v.propane->batteryVolts;
        p["tx"] = v.propane->tiltX;
        p["ty"] = v.propane->tiltY;
        p["id"] = v.propane->sensorID;
        if (v.propaneTrustedAt) p["mmAge"] = ageS(v.propaneTrustedAt, now);
        addAge(p, v.propaneAt, now);
    }
    if (v.fridge && v.fridge->temperatureC) {
        JsonObject f = s["fridge"].to<JsonObject>();
        f["f"] = *v.fridge->temperatureC * 9 / 5 + 32;
        if (v.fridge->humidityPercent) f["rh"] = *v.fridge->humidityPercent;
        if (v.fridge->batteryPercent) f["bat"] = *v.fridge->batteryPercent;
        addAge(f, v.fridgeAt, now);
    }
    if (v.dish) {
        // Same shape as JunoKit's Starlink.Summary (Codable), plus "age".
        static const char* kStates[] = {"online", "obstructed", "noSignal", "offline", "accountIssue"};
        const auto& x = *v.dish;
        JsonObject d = s["starlink"].to<JsonObject>();
        d["state"] = kStates[int(x.state)];
        if (x.latencyMs) d["latencyMs"] = *x.latencyMs;
        if (x.upFraction) d["upFraction"] = *x.upFraction;
        d["dishUptimeS"] = x.dishUptimeS;
        if (x.obstructedFraction) d["obstructedFraction"] = *x.obstructedFraction;
        if (x.packetLoss) d["packetLoss"] = *x.packetLoss;
        if (x.downlinkBps) d["downlinkBps"] = *x.downlinkBps;
        if (x.powerNowW) d["powerNowW"] = *x.powerNowW;
        if (x.powerAvgW) d["powerAvgW"] = *x.powerAvgW;
        if (x.powerMinW) d["powerMinW"] = *x.powerMinW;
        if (x.powerMaxW) d["powerMaxW"] = *x.powerMaxW;
        JsonArray drops = d["dropouts"].to<JsonArray>();
        for (const auto& o : x.dropouts) {
            JsonObject j = drops.add<JsonObject>();
            j["cause"] = o.cause;
            j["count"] = o.count;
            j["seconds"] = o.seconds;
        }
        if (!x.alert.empty()) d["alert"] = x.alert;
        addAge(d, v.dishAt, now);
    }
}

void buildHealth(JsonObject h) {
    h["fw"] = kFirmware;
    h["up"] = nowMs() / kSecond;
    h["reset"] = reset;
    h["heapKB"] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    h["heapLowKB"] = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024;
    h["psramKB"] = ESP.getFreePsram() / 1024;
    h["chipC"] = std::round(temperatureRead());
    h["history"] = history::count();
    h["events"] = rules::count();
    h["wifi"] = WiFi.RSSI();
    h["confirmed"] = !ota::pendingVerify();
    if (addHealth) addHealth(h);
}

// ---- Messages to the server

void sendHello() {
    JsonDocument d;
    d["t"] = "hello";
    d["boot"] = boot;
    d["fw"] = kFirmware;
    d["reset"] = reset;
    d["up"] = nowMs() / kSecond;
    d["cfg"] = settingsVersion;
    buildHealth(d["h"].to<JsonObject>());
    sendJson(d);
}

void sendSnapshot(const char* type) {
    JsonDocument d;
    d["t"] = type;
    d["at"] = uint32_t(time(nullptr));
    buildSnapshot(d["s"].to<JsonObject>());
    buildHealth(d["h"].to<JsonObject>());  // small; keeps Juno's hub card current while watching
    sendJson(d);
}

void putValue(JsonArray row, int16_t v) {
    if (v == kUnknown) row.add(nullptr);
    else row.add(v);
}
void putByte(JsonArray row, uint8_t v) {
    if (v == 0xFF) row.add(nullptr);
    else row.add(v);
}

/// Sends up to one message of history the server doesn't have yet, oldest first.
void backfillHistory() {
    if (!backfillingHistory) return;
    const size_t total = history::count();
    JsonDocument d;
    d["t"] = "hist";
    JsonArray rows = d["rows"].to<JsonArray>();
    uint32_t newest = histUpTo;
    for (size_t back = total; back-- > 0 && rows.size() < kRowsPerMessage;) {
        Sample s;
        if (!history::at(back, s)) continue;
        const uint32_t minute = clock::epochForUptime(uint64_t(s.upMin) * 60) / 60;
        if (minute <= histUpTo) continue;
        JsonArray r = rows.add<JsonArray>();
        r.add(minute);
        putValue(r, s.batterySoc);
        putValue(r, s.batteryCentiV);
        putValue(r, s.batteryDeciA);
        putValue(r, s.solarW);
        putValue(r, s.solarYieldDaWh);
        putValue(r, s.fridgeDeciF);
        putValue(r, s.propaneMM);
        putValue(r, s.heaterRoom);
        putByte(r, s.heaterState);
        putByte(r, s.heaterFlags);
        putByte(r, s.dishState);
        putValue(r, s.dishLatencyMs);
        newest = minute;
    }
    if (rows.size() == 0) {
        backfillingHistory = false;
        return;
    }
    sendJson(d);
    histUpTo = newest;
}

/// Sends events the server doesn't have yet (this boot), oldest first, a few per call.
void sendEvents() {
    const size_t total = rules::count();
    size_t sent = 0;
    for (size_t back = total; back-- > 0 && sent < kEventsPerPoll;) {
        Event e;
        if (!rules::at(back, e) || e.id <= eventsUpTo) continue;
        JsonDocument d;
        d["t"] = "event";
        d["id"] = e.id;
        d["at"] = clock::epochForUptime(e.upS);
        d["lvl"] = e.level == Level::urgent ? "urgent" : e.level == Level::warning ? "warning" : "info";
        d["rule"] = e.rule;
        d["text"] = e.text;
        sendJson(d);
        eventsUpTo = e.id;
        sent++;
    }
}

// ---- Messages from the server

void applySettings(JsonObject s) {
    settingsVersion = s["v"] | settingsVersion;
    std::string json;
    serializeJson(s, json);
    prefs.putUInt("cfgV", settingsVersion);
    prefs.putString("cfg", json.c_str());
    console.printf("uplink: settings v%lu saved\n", (unsigned long)settingsVersion);
    // Phase 6 applies rules and the propane full mark from here.
}

void onMessage(const char* text, size_t n) {
    JsonDocument d;
    if (deserializeJson(d, text, n)) return;
    const char* t = d["t"] | "";
    if (!strcmp(t, "welcome")) {
        histUpTo = d["histUpTo"] | 0;
        eventsUpTo = d["eventsUpTo"] | 0;
        welcomed = true;
        backfillingHistory = true;
        console.printf("uplink: welcome (server has history to minute %lu, events to #%lu)\n",
                       (unsigned long)histUpTo, (unsigned long)eventsUpTo);
    } else if (!strcmp(t, "live")) {
        liveMode = d["on"] | false;
        console.printf("uplink: live %s\n", liveMode ? "on (Juno is watching)" : "off");
        if (liveMode) lastSnap = 0;
    } else if (!strcmp(t, "cmd")) {
        std::string heater;
        serializeJson(d["heater"], heater);
        commands.push_back({d["id"] | "", heater});
    } else if (!strcmp(t, "settings")) {
        applySettings(d.as<JsonObject>());
    }
}

void onEvent(WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED:
            open = true;
            welcomed = false;
            liveMode = false;
            lastBeat = 0;  // a fresh snapshot as soon as the server has welcomed us
            console.printf("uplink: connected\n");
            sendHello();
            break;
        case WStype_DISCONNECTED:
            if (open) console.printf("uplink: disconnected\n");
            open = welcomed = liveMode = false;
            break;
        case WStype_TEXT:
            onMessage(reinterpret_cast<const char*>(payload), length);
            break;
        default:
            break;
    }
}

void start() {
    const std::string auth = std::string("Authorization: Bearer ") + HUB_TOKEN;
    ws.setExtraHeaders(auth.c_str());
#if SERVER_TLS
    ws.beginSslWithCA(SERVER_HOST, SERVER_PORT, "/hub", SERVER_ROOT_CAS);
#else
    ws.begin(SERVER_HOST, SERVER_PORT, "/hub");
#endif
    ws.onEvent(onEvent);
    ws.setReconnectInterval(5000);
    // Ping every 60 s; drop after 3 missed pongs (a Starlink handover can kill the socket silently).
    ws.enableHeartbeat(60'000, 10'000, 3);
    started = true;
    console.printf("uplink: connecting to %s:%d%s\n", SERVER_HOST, SERVER_PORT, SERVER_TLS ? " (TLS)" : "");
}

void stop() {
    if (!started) return;
    ws.disconnect();
    started = open = welcomed = liveMode = false;
}
}  // namespace

void begin(const char* resetReason, CommandHandler onCommand, HealthExtras extras) {
    reset = resetReason;
    handleCommand = std::move(onCommand);
    addHealth = std::move(extras);
    snprintf(boot, sizeof boot, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    prefs.begin("uplink", false);
    settingsVersion = prefs.getUInt("cfgV", 0);
}

void poll() {
    // Needs the van Wi-Fi and a synced clock (history and events carry real times).
    if (!net::connected() || !clock::synced()) {
        stop();
        return;
    }
    if (!started) start();
    ws.loop();
    if (!open || !welcomed) return;

    backfillHistory();
    sendEvents();

    const Millis now = nowMs();
    if (liveMode && now - lastSnap >= kSnapEvery) {
        lastSnap = now;
        sendSnapshot("snap");
    }
    if (!lastBeat || now - lastBeat >= kBeatEvery) {
        lastBeat = now;
        sendSnapshot("beat");
    }

    // Commands run here, outside the WebSocket callback, because a heater visit takes seconds.
    while (!commands.empty()) {
        Pending c = commands.front();
        commands.erase(commands.begin());
        CommandResult r = handleCommand ? handleCommand(c.heater) : CommandResult{false, "no handler", ""};
        JsonDocument d;
        d["t"] = "ack";
        d["id"] = c.id;
        d["ok"] = r.ok;
        if (!r.why.empty()) d["why"] = r.why;
        if (!r.heaterJson.empty()) d["heater"] = serialized(r.heaterJson);
        sendJson(d);
    }
}

bool connected() { return open && welcomed; }
bool live() { return connected() && liveMode; }

std::string status() {
    if (!started) return "server off";
    if (!open) return "server connecting";
    return liveMode ? "server live" : "server connected";
}

}  // namespace hub::uplink
