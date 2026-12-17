#include "log.h"
#include "problem_watch.h"
#include "problems.h"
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
uint32_t logsUpTo = 0;    // newest log line id (this boot) the server has
uint32_t problemsUpTo = 0;  // newest problem change id (this boot) the server has
bool kindsSent = false;     // the catalogue, once per connection
volatile bool testWanted = false;  // the hub screen's test button (screen task); sent from poll()
constexpr size_t kProblemsPerMessage = 10;
constexpr uint32_t kLateAfterS = 10 * 60;  // a change sent later than this says when it happened
constexpr size_t kLogsPerMessage = 20;
Millis downSince = 0;     // when the server link was lost (0: up, or never up this boot)
bool everConnected = false;
bool backfillingHistory = false;

// Restoring history after a restart: the server keeps every minute the hub sent, so once a boot the
// hub asks for what's older than its own oldest row, a page at a time, then puts it ahead (history.h).
constexpr size_t kRestorePage = 60;  // ~13 KB parsed: internal RAM is the tight one
bool restored = false;            // done this boot (or nothing to ask for)
Sample* restoring = nullptr;      // rows so far (PSRAM), oldest first; null when not restoring
size_t restoringCount = 0;
uint32_t restoreBefore = 0;       // epoch minute: rows before this
int64_t bootMinute = 0;           // epoch minute of uptime minute 0, for turning rows back into samples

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

void requestHistory(uint32_t after) {
    JsonDocument d;
    d["t"] = "histReq";
    d["after"] = after;
    d["before"] = restoreBefore;
    d["max"] = kRestorePage;
    sendJson(d);
}

/// After `welcome`, once a boot: asks for the rows older than the hub's oldest (up to 7 days' worth).
void startRestore() {
    if (restored || restoring || !clock::synced()) return;
    bootMinute = int64_t(clock::epochForUptime(0) / 60);
    int32_t oldest = 0;
    restoreBefore = history::oldest(oldest) ? uint32_t(bootMinute + oldest) : uint32_t(time(nullptr) / 60);
    restoring = static_cast<Sample*>(ps_malloc(kHistoryCapacity * sizeof(Sample)));
    if (!restoring) return void(restored = true);
    restoringCount = 0;
    requestHistory(restoreBefore - kHistoryCapacity - 1);
}

void stopRestore() {
    free(restoring);
    restoring = nullptr;
}

int16_t getValue(JsonVariantConst v) { return v.isNull() ? kUnknown : int16_t(v.as<int>()); }
uint8_t getByte(JsonVariantConst v) { return v.isNull() ? 0xFF : uint8_t(v.as<int>()); }

/// A page of history from the server (the row layout backfillHistory sends).
void onHistory(JsonObjectConst d) {
    if (!restoring) return;
    uint32_t last = 0;
    for (JsonArrayConst r : d["rows"].as<JsonArrayConst>()) {
        if (r.size() < 13 || restoringCount >= kHistoryCapacity) continue;
        last = r[0].as<uint32_t>();
        Sample& s = restoring[restoringCount++];
        s.upMin = int32_t(int64_t(last) - bootMinute);
        s.batterySoc = getValue(r[1]), s.batteryCentiV = getValue(r[2]), s.batteryDeciA = getValue(r[3]);
        s.solarW = getValue(r[4]), s.solarYieldDaWh = getValue(r[5]), s.fridgeDeciF = getValue(r[6]);
        s.propaneMM = getValue(r[7]), s.heaterRoom = getValue(r[8]);
        s.heaterState = getByte(r[9]), s.heaterFlags = getByte(r[10]), s.dishState = getByte(r[11]);
        s.dishLatencyMs = getValue(r[12]);
        s.co2Ppm = r.size() > 13 ? getValue(r[13]) : kUnknown;
    }
    if ((d["more"] | false) && last && restoringCount < kHistoryCapacity) return requestHistory(last);
    const size_t added = history::restoreOlder(restoring, restoringCount);
    log::info("uplink: restored %u minutes of history from the server", unsigned(added));
    stopRestore();
    restored = true;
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
        const uint32_t minute = clock::epochForUptime(int64_t(s.upMin) * 60) / 60;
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
        putValue(r, s.co2Ppm);  // index 13: rows from before the CO2 sensor end at 12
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
/// The day series (messages::buildDay): after welcome and each time it changes (about once a minute).
uint32_t daySent = UINT32_MAX;
void sendDay() {
    const uint32_t v = history::dayVersion();
    if (v == daySent || v == 0) return;
    JsonDocument d;
    d["t"] = "day";
    messages::buildDay(d.as<JsonObject>());
    sendJson(d);
    daySent = v;
}

void sendSettings() {
    const uint32_t v = settings::version();
    if (v == settingsSent) return;
    JsonDocument d;
    deserializeJson(d, settings::json());
    d["t"] = "settings";
    sendJson(d);
    settingsSent = v;
}

/// "92 min", "3 h 5 min", "40 s"
std::string duration(Millis ms) {
    char b[24];
    const unsigned long s = ms / kSecond;
    if (s < 60) snprintf(b, sizeof b, "%lu s", s);
    else if (s < 3600) snprintf(b, sizeof b, "%lu min", s / 60);
    else snprintf(b, sizeof b, "%lu h %lu min", s / 3600, s / 60 % 60);
    return b;
}

/// The problem catalogue (Juno builds its notification switches from it), once per connection.
void sendProblemKinds() {
    if (kindsSent) return;
    JsonDocument d;
    d["t"] = "problemKinds";
    problems::catalogue(d["kinds"].to<JsonArray>());
    sendJson(d);
    kindsSent = true;
}

/// Sends problem changes the server doesn't have yet (this boot), oldest first. Catch-up rule
/// (docs/NOTIFICATIONS.md §7): an episode that started and cleared while unsent (Starlink was off) is
/// logs only; one still active is sent, saying when it started if that was a while ago.
void sendProblems() {
    std::vector<problems::Queued> unsent;  // oldest first
    for (size_t back = problems::count(); back-- > 0;) {
        problems::Queued q;
        if (problems::at(back, q) && q.id > problemsUpTo) unsent.push_back(q);
    }
    if (unsent.empty()) return;
    std::vector<Unsent> pending;
    for (const auto& q : unsent) pending.push_back({q.episode, ProblemChange::Type(q.type)});
    const std::vector<bool> send = catchUp(pending);
    JsonDocument d;
    d["t"] = "problems";
    JsonArray changes = d["changes"].to<JsonArray>();
    uint32_t newest = problemsUpTo;
    const uint32_t nowS = uint32_t(nowMs() / kSecond);
    for (size_t i = 0; i < unsent.size(); i++) {
        const problems::Queued& q = unsent[i];
        if (changes.size() >= kProblemsPerMessage) break;
        newest = q.id;
        if (!send[i]) {
            if (q.type == uint8_t(ProblemChange::Type::cleared))
                log::info("problem %s came and went while offline: logs only", q.key);
            continue;
        }
        JsonObject c = changes.add<JsonObject>();
        c["id"] = q.id;
        c["episode"] = q.episode;
        c["type"] = changeTypeName(ProblemChange::Type(q.type));
        c["key"] = q.key;
        c["title"] = q.title;
        c["tap"] = q.tap;
        c["level"] = notifyLevelName(NotifyLevel(q.level));
        c["text"] = q.text;
        const uint32_t at = clock::epochForUptime(q.upS);
        c["at"] = at;
        if (nowS - q.upS > kLateAfterS && at) {  // the van's own time of day: "2:49 PM"
            char t[16];
            const time_t tt = at;
            struct tm lt;
            localtime_r(&tt, &lt);
            strftime(t, sizeof t, "%l:%M %p", &lt);
            c["late"] = t[0] == ' ' ? t + 1 : t;
        }
    }
    if (changes.size()) sendJson(d);
    problemsUpTo = newest;
}

/// Sends log lines the server doesn't have yet (this boot), oldest first, a batch per call.
void sendLogs() {
    const size_t total = log::count();
    JsonDocument d;
    d["t"] = "log";
    JsonArray lines = d["lines"].to<JsonArray>();
    uint32_t newest = logsUpTo;
    for (size_t back = total; back-- > 0 && lines.size() < kLogsPerMessage;) {
        log::Line l;
        if (!log::at(back, l) || l.id <= logsUpTo) continue;
        JsonArray a = lines.add<JsonArray>();
        a.add(l.id);
        a.add(clock::epochForUptime(l.upS));
        a.add(log::levelName(l.level));
        a.add(l.text);
        newest = l.id;
    }
    if (lines.size() == 0) return;
    sendJson(d);
    logsUpTo = newest;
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
        logsUpTo = d["logsUpTo"] | 0;
        problemsUpTo = d["problemsUpTo"] | 0;
        kindsSent = false;  // an older server doesn't say: it gets them all (and ignores them)
        welcomed = true;
        backfillingHistory = true;
        log::info("uplink: welcome (server has history to minute %lu, events to #%lu)",
                       (unsigned long)histUpTo, (unsigned long)eventsUpTo);
        startRestore();
        daySent = UINT32_MAX;  // the server gets it again
    } else if (!strcmp(t, "live")) {
        liveMode = d["on"] | false;
        log::info("uplink: live %s", liveMode ? "on (Juno is watching)" : "off");
        if (liveMode) lastSnap = 0;
    } else if (!strcmp(t, "cmd")) {
        std::string heater;
        serializeJson(d["heater"], heater);
        commands.push_back({d["id"] | "", heater});
    } else if (!strcmp(t, "settings")) {
        applySettings(d.as<JsonObject>());
    } else if (!strcmp(t, "history")) {
        onHistory(d.as<JsonObjectConst>());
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
            if (downSince) log::info("server: connected (unreachable for %s)", duration(nowMs() - downSince).c_str());
            else if (!everConnected) log::info("server: connected");
            downSince = 0, everConnected = true;
            sendHello();
            break;
        case WStype_DISCONNECTED:
            if (open) log::warn("server: disconnected"), downSince = nowMs();
            open = welcomed = liveMode = false;
            stopRestore();  // asked again on the next welcome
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
    if (open) log::warn("server: disconnected (no Wi-Fi)"), downSince = nowMs();
    started = open = welcomed = liveMode = false;  // before disconnect(): its callback mustn't log again
    ws.disconnect();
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

    // History: sent on welcome (what the server lacks), then each new minute as it's recorded, so the
    // server's copy (and what a restart restores) is never more than a minute behind.
    if (!backfillingHistory) {
        Sample newest;
        if (history::at(0, newest) && clock::epochForUptime(int64_t(newest.upMin) * 60) / 60 > histUpTo)
            backfillingHistory = true;
    }
    backfillHistory();
    sendEvents();
    sendLogs();
    sendProblemKinds();
    sendProblems();
    if (testWanted) {
        testWanted = false;
        JsonDocument d;
        d["t"] = "notifyTest";
        sendJson(d);
        log::info("notifications: test asked for from the hub screen");
    }
    sendSettings();
    sendDay();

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

bool requestTestNotification() {
    if (!connected()) return false;
    testWanted = true;
    return true;
}
const char* bootId() { return boot; }
uint32_t settingsVersion() { return settings::version(); }
bool live() { return connected() && liveMode; }

std::string status() {
    if (!started) return "server off";
    if (!open) return "server connecting";
    return liveMode ? "server live" : "server connected";
}

}  // namespace hub::uplink
