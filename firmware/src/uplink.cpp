#include "uplink.h"

#include <ArduinoJson.h>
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
#include "config.h"
#include "messages.h"
#include "server_roots.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

#ifdef HUB_TEST_BAD_SERVER  // rollback test build only: a server that can't be reached
#undef HUB_SERVER_HOST
#define HUB_SERVER_HOST "juno-hub-does-not-exist.invalid"
#endif

namespace hub::uplink {

namespace {
constexpr Millis kBeatEvery = 15 * kMinute;
constexpr Millis kSnapEvery = 5 * kSecond;
constexpr size_t kRowsPerMessage = 60;
constexpr size_t kEventsPerPoll = 20;

WebSocketsClient ws;
CommandHandler handleCommand;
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


void sendJson(JsonDocument& doc) {
    std::string out;
    serializeJson(doc, out);
    ws.sendTXT(out.c_str(), out.size());
}

// ---- Messages to the server

void sendHello() {
    JsonDocument d;
    d["t"] = "hello";
    d["boot"] = boot;
    d["fw"] = messages::kFirmware;
    d["reset"] = reset;
    d["up"] = nowMs() / kSecond;
    d["cfg"] = settings::version();
    messages::buildHealth(d["h"].to<JsonObject>());
    sendJson(d);
}

void sendSnapshot(const char* type) {
    JsonDocument d;
    d["t"] = type;
    d["at"] = uint32_t(time(nullptr));
    messages::buildSnapshot(d["s"].to<JsonObject>());
    messages::buildHealth(d["h"].to<JsonObject>());  // small; keeps Juno's hub card current while watching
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

/// The hub owns its settings: the server gets them after `welcome` and after any change, keeps that
/// copy and passes it to Juno (an older hub never sends them; the server doesn't need them).
uint32_t settingsSent = UINT32_MAX;
void sendSettings() {
    const uint32_t v = settings::version();
    if (v == settingsSent) return;
    JsonDocument d;
    deserializeJson(d, settings::json());
    d["t"] = "settings";
    sendJson(d);
    settingsSent = v;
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
    std::string json;
    serializeJson(s, json);
    settings::fromServer(json);  // kept if newer than the hub's (settings.cpp)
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
            settingsSent = UINT32_MAX;  // a new connection: send them again after welcome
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
#if HUB_SERVER_TLS
    ws.beginSslWithCA(HUB_SERVER_HOST, HUB_SERVER_PORT, "/hub", SERVER_ROOT_CAS);
#else
    ws.begin(HUB_SERVER_HOST, HUB_SERVER_PORT, "/hub");
#endif
    ws.onEvent(onEvent);
    ws.setReconnectInterval(5000);
    // Ping every 60 s; drop after 3 missed pongs (a Starlink handover can kill the socket silently).
    ws.enableHeartbeat(60'000, 10'000, 3);
    started = true;
    console.printf("uplink: connecting to %s:%d%s\n", HUB_SERVER_HOST, HUB_SERVER_PORT, HUB_SERVER_TLS ? " (TLS)" : "");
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
    messages::setHealthContext(resetReason, std::move(extras));
    snprintf(boot, sizeof boot, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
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
    sendSettings();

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
const char* bootId() { return boot; }
uint32_t settingsVersion() { return settings::version(); }
bool live() { return connected() && liveMode; }

std::string status() {
    if (!started) return "server off";
    if (!open) return "server connecting";
    return liveMode ? "server live" : "server connected";
}

}  // namespace hub::uplink
