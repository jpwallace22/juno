#include "log.h"
#include "problem_watch.h"
#include "problems.h"
#include "uplink.h"

#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <esp_random.h>

#include <atomic>
#include <cmath>
#include <mutex>

#include "clock.h"
#include "command_id.h"
#include "console.h"
#include "history.h"
#include "net.h"
#include "ota.h"
#include <WiFi.h>
#include "config.h"
#include "messages.h"
#include "sample_row.h"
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

// The certificates built into the framework (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE).
extern const uint8_t kRootsStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t kRootsEnd[] asm("_binary_x509_crt_bundle_end");

WebSocketsClient ws;
CommandHandler handleCommand;
const char* reset = "?";
char boot[17];  // random per boot, so the server knows problem episodes and log ids restarted
bool started = false, open = false, welcomed = false, liveMode = false;
Millis lastBeat = 0, lastSnap = 0;

// Backfill progress (set by "welcome").
uint32_t histUpTo = 0;             // newest minute the server has
uint32_t logsUpTo = 0;             // newest log line id (this boot) the server has
uint32_t problemsUpTo = 0;         // newest problem change id (this boot) the server has
bool settingsTimed = false;        // the server keeps when each setting was changed (`can`)
bool kindsSent = false;            // the catalogue, once per connection
volatile bool testWanted = false;  // the hub screen's test button (screen task); sent from poll()
constexpr size_t kProblemsPerMessage = 10;
constexpr size_t kLogsPerMessage = 20;
Millis downSince = 0;  // when the server link was lost (0: up, or never up this boot)
bool everConnected = false;
bool backfillingHistory = false;

// Restoring history after a restart: the server keeps every minute the hub sent, so once a boot the
// hub asks for what's older than its own oldest row, a page at a time, then puts it ahead (history.h).
constexpr size_t kRestorePage = 60;  // ~13 KB parsed: internal RAM is the tight one
bool restored = false;               // done this boot (or nothing to ask for)
Sample* restoring = nullptr;         // rows so far (PSRAM), oldest first; null when not restoring
size_t restoringCount = 0;
uint32_t restoreBefore = 0;  // epoch minute: rows before this
int64_t bootMinute = 0;      // epoch minute of uptime minute 0, for turning rows back into samples

// Commands wait here until poll() is out of the WebSocket's callback.
struct Pending {
    std::string id, heater, fan;
    Millis at = 0;
};
std::vector<Pending> commands;

bool sendJson(JsonDocument& doc) {
    std::string out;
    serializeJson(doc, out);
    return ws.sendTXT(out.c_str(), out.size());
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
    d["can"].add("settingsAt");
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

/// A page of history from the server (sample_row.h).
void onHistory(JsonObjectConst d) {
    if (!restoring) return;
    uint32_t last = 0;
    for (JsonArrayConst r : d["rows"].as<JsonArrayConst>()) {
        const auto row = readRow(r, bootMinute);
        if (!row || restoringCount >= kHistoryCapacity) continue;
        last = r[0].as<uint32_t>();
        restoring[restoringCount++] = *row;
    }
    if ((d["more"] | false) && last && restoringCount < kHistoryCapacity) return requestHistory(last);
    const size_t added = history::restoreOlder(restoring, restoringCount);
    log::info("uplink: restored %u minutes of history from the server", unsigned(added));
    stopRestore();
    restored = true;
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
        writeRow(rows.add<JsonArray>(), s, minute);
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
/// copy and passes it to Juno.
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

/// Episodes the phone showed itself over Bluetooth while the server was out of reach.
void sendTold() {
    const auto told = problems::takeTold();
    if (told.empty()) return;
    JsonDocument d;
    d["t"] = "told";
    JsonArray items = d["items"].to<JsonArray>();
    for (const auto& t : told) {
        JsonObject o = items.add<JsonObject>();
        o["episode"] = t.episode;
        o["install"] = t.install;
    }
    sendJson(d);
}

/// Sends problem changes the server doesn't have yet (this boot), oldest first. Catch-up rule
/// (docs/NOTIFICATIONS.md): an episode that started and cleared while unsent (Starlink was off) is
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
    for (size_t i = 0; i < unsent.size(); i++) {
        const problems::Queued& q = unsent[i];
        if (changes.size() >= kProblemsPerMessage) break;
        newest = q.id;
        if (!send[i]) {
            if (q.type == uint8_t(ProblemChange::Type::cleared))
                log::info("problem %s came and went while offline: logs only", q.key);
            continue;
        }
        problems::toJson(q, changes.add<JsonObject>());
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
    log::sent(logsUpTo);
}

void sendAnswer(const std::string& id, const CommandResult& r) {
    JsonDocument d;
    d["t"] = "ack";
    d["id"] = id;
    d["ok"] = r.ok;
    if (!r.why.empty()) d["why"] = r.why;
    if (!r.heaterJson.empty()) d["heater"] = serialized(r.heaterJson);
    if (!r.fanJson.empty()) d["fan"] = serialized(r.fanJson);
    if (!open || !sendJson(d))
        log::warn("cmd %s: the server is gone, so it doesn't get the answer", shortId(id).c_str());
}

// ---- Messages from the server

void applySettings(JsonObject s) {
    std::string json;
    serializeJson(s, json);
    settings::fromServer(json, settingsTimed);
}

void onMessage(const char* text, size_t n) {
    JsonDocument d;
    if (const auto e = deserializeJson(d, text, n))
        return log::warn("server: a message it can't read (%s): dropped", e.c_str());
    const char* t = d["t"] | "";
    if (!strcmp(t, "welcome")) {
        histUpTo = d["histUpTo"] | 0;
        logsUpTo = d["logsUpTo"] | 0;
        if (const uint32_t n = log::lost(logsUpTo))
            log::warn("log: %lu older lines are gone: it filled up while the server was out of reach",
                      (unsigned long)n);
        log::sent(logsUpTo);
        problemsUpTo = d["problemsUpTo"] | 0;
        settingsTimed = false;
        for (JsonVariantConst c : d["can"].as<JsonArrayConst>()) settingsTimed |= c == "settingsAt";
        kindsSent = false;  // the catalogue again, on every connection
        welcomed = true;
        backfillingHistory = true;
        log::info("uplink: welcome (server has history to minute %lu)", (unsigned long)histUpTo);
        startRestore();
        daySent = UINT32_MAX;  // the server gets it again
    } else if (!strcmp(t, "live")) {
        liveMode = d["on"] | false;
        log::info("uplink: live %s", liveMode ? "on (Juno is watching)" : "off");
        if (liveMode) lastSnap = 0;
    } else if (!strcmp(t, "cmd")) {
        Pending c;
        c.id = d["id"] | "", c.at = nowMs();
        if (!d["fan"].isNull()) serializeJson(d["fan"], c.fan);
        else serializeJson(d["heater"], c.heater);
        commands.push_back(c);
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
        case WStype_TEXT: onMessage(reinterpret_cast<const char*>(payload), length); break;
        default: break;
    }
}

void start() {
    const std::string auth = std::string("Authorization: Bearer ") + HUB_TOKEN;
    ws.setExtraHeaders(auth.c_str());
#if HUB_SERVER_TLS
    ws.beginSslWithBundle(HUB_SERVER_HOST, HUB_SERVER_PORT, "/hub", kRootsStart, size_t(kRootsEnd - kRootsStart));
#else
    ws.begin(HUB_SERVER_HOST, HUB_SERVER_PORT, "/hub");
#endif
    ws.onEvent(onEvent);
    // Connecting holds up the main loop, and so every command: seldom enough that it's mostly free (platformio.ini
    // limits each try).
    ws.setReconnectInterval(15'000);
    // A Starlink handover can kill the connection silently: noticed in about 25 s. Two misses, as reaching
    // the dish can hold the loop past one.
    ws.enableHeartbeat(15'000, 5'000, 2);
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
    // Needs the van Wi-Fi and the internet's time this boot (history carries real times; a clock restored
    // after a restart is only trusted once the internet has confirmed it).
    if (!net::connected() || !clock::verified()) {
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
    sendLogs();
    sendProblemKinds();
    sendSettings();  // before the problems: a switch turned off while offline counts for them
    sendTold();      // before the problems: a phone already told over Bluetooth isn't pushed them
    sendProblems();
    if (testWanted) {
        testWanted = false;
        JsonDocument d;
        d["t"] = "notifyTest";
        sendJson(d);
        log::info("notifications: test asked for from the hub screen");
    }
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

    // Commands run here, outside the WebSocket callback. The heater's answer comes seconds later (main.cpp).
    while (!commands.empty()) {
        Pending c = commands.front();
        commands.erase(commands.begin());
        const Command command{c.id, "the server", c.heater, c.fan, c.at};
        handleCommand(command, [id = c.id](const CommandResult& r) { sendAnswer(id, r); });
    }
}

bool connected() { return open && welcomed; }

uint32_t problemsSentUpTo() { return problemsUpTo; }

bool requestTestNotification() {
    if (!connected()) return false;
    testWanted = true;
    return true;
}
const char* bootId() { return boot; }
std::string newCommandId() {
    static std::atomic<uint32_t> made{0};
    return madeId(boot, ++made);
}
uint32_t settingsVersion() { return settings::version(); }
bool live() { return connected() && liveMode; }

std::string status() {
    if (!started) return "server off";
    if (!open) return "server connecting";
    return liveMode ? "server live" : "server connected";
}

}  // namespace hub::uplink
