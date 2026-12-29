#include "log.h"
#include "problem_watch.h"
#include "requests.h"
#include "uplink.h"

#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <esp_random.h>

#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>

#include "clock.h"
#include "clock_offset.h"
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

// Between the tasks: what came in waits for the main loop, which runs commands and writes flash, and the answers wait
// for the internet task, whose socket it is.
struct Arrival {
    std::string id, heater, fan;  // a command
    std::string settings;         // or the server's settings
    bool timed = false;           // which it keeps the times of
    Millis at = 0;
    std::optional<Millis> made;  // by our clock
};
struct Answer {
    std::string id;
    CommandResult result;
};
std::mutex mu;  // the next two
std::deque<Arrival> arrivals;
std::deque<Answer> answers;
std::atomic<bool> started{false}, open{false}, welcomed{false}, liveMode{false};  // written by the internet task
std::atomic<bool> testWanted{false};                                              // the hub screen's test button

// Set once, in begin().
CommandHandler handleCommand;
const char* reset = "?";
char boot[17];  // random per boot, so the server knows problem episodes and log ids restarted

// Everything below is the internet task's own.
WebSocketsClient ws;
Millis lastBeat = 0, lastSnap = 0;
ClockOffset serverClock;  // written under `mu`: any task may ask the time
Millis clockAsked = 0;
uint32_t pressesSent = 0;

// Backfill progress (set by "welcome").
uint32_t histUpTo = 0;               // newest minute the server has
uint32_t logsUpTo = 0;               // newest log line id (this boot) the server has
uint32_t problemsSent = UINT32_MAX;  // the version of the list of problems the server has (none yet)
bool serverLists = false;            // it takes that list (`can`)
bool settingsTimed = false;          // the server keeps when each setting was changed (`can`)
bool kindsSent = false;              // the catalogue, once per connection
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

bool send(const std::string& json) { return ws.sendTXT(json.c_str(), json.size()); }
bool sendJson(JsonDocument& doc) {
    std::string out;
    serializeJson(doc, out);
    return send(out);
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
    d["can"].add("problemsNow");
    messages::buildHealth(d["h"].to<JsonObject>());
    sendJson(d);
}

/// Asks the server its time: a press through it says when it was made by that clock.
void askClock() {
    clockAsked = nowMs();
    JsonDocument d;
    d["t"] = "clock";
    d["mine"] = clockAsked;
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
    send(messages::day());
    daySent = v;
}

void sendSettings() {
    const uint32_t v = settings::version();
    if (v == settingsSent) return;
    send(messages::settings());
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
    send(messages::problemKinds());
    kindsSent = true;
}

/// Problems the phone showed itself over Bluetooth while the server was out of reach.
void sendTold() {
    const auto told = problems::takeTold();
    if (told.empty()) return;
    JsonDocument d;
    d["t"] = "told";
    JsonArray items = d["items"].to<JsonArray>();
    for (const auto& t : told) {
        JsonObject o = items.add<JsonObject>();
        o["id"] = t.id;
        o["install"] = t.install;
    }
    sendJson(d);
}

/// What's wrong, the whole list: after `welcome` and whenever it has something new to say (docs/NOTIFICATIONS.md).
void sendProblems() {
    const uint32_t v = problems::version();
    if (!serverLists || v == problemsSent) return;
    JsonDocument d;
    d["t"] = "problemsNow";
    problems::list(d.as<JsonObject>());
    if (!sendJson(d)) return;
    problems::sent();
    problemsSent = v;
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

void sendAnswer(const Answer& a) {
    const CommandResult& r = a.result;
    if (!open || !send(messages::ack(a.id, r.ok, r.why, r.heaterJson, r.fanJson)))
        log::warn("cmd %s: the server is gone, so it doesn't get the answer", shortId(a.id).c_str());
}

void sendAnswers() {
    std::deque<Answer> now;
    {
        std::lock_guard<std::mutex> lock(mu);
        now.swap(answers);
    }
    for (const Answer& a : now) sendAnswer(a);
}

// ---- Messages from the server

void arrived(Arrival a) {
    a.at = nowMs();
    std::lock_guard<std::mutex> lock(mu);
    arrivals.push_back(std::move(a));
}

void applySettings(JsonObject s) {
    Arrival a;
    serializeJson(s, a.settings);
    a.timed = settingsTimed;
    arrived(std::move(a));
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
        problemsSent = UINT32_MAX;
        settingsTimed = serverLists = false;
        for (JsonVariantConst c : d["can"].as<JsonArrayConst>())
            settingsTimed |= c == "settingsAt", serverLists |= c == "problemsNow";
        if (!serverLists) log::warn("server: an older version, which can't be told of problems: no notifications");
        kindsSent = false;  // the catalogue again, on every connection
        welcomed = true;
        backfillingHistory = true;
        log::info("uplink: welcome (server has history to minute %lu)", (unsigned long)histUpTo);
        startRestore();
        daySent = UINT32_MAX;  // the server gets it again
        askClock();
    } else if (!strcmp(t, "live")) {
        liveMode = d["on"] | false;
        log::info("uplink: live %s", liveMode ? "on (Juno is watching)" : "off");
        if (liveMode) lastSnap = 0;
    } else if (!strcmp(t, "cmd")) {
        Arrival c;
        c.id = d["id"] | "";
        // In the server's clock. Not known yet: it counts from when it came in.
        if (d["made"].is<int64_t>()) c.made = serverClock.ours(d["made"].as<int64_t>()).value_or(nowMs());
        if (!d["fan"].isNull()) serializeJson(d["fan"], c.fan);
        else serializeJson(d["heater"], c.heater);
        arrived(std::move(c));
    } else if (!strcmp(t, "clock")) {
        std::lock_guard<std::mutex> lock(mu);
        if (d["mine"].is<Millis>() && d["now"].is<int64_t>())
            serverClock.answered(d["mine"].as<Millis>(), d["now"].as<int64_t>(), nowMs());
    } else if (!strcmp(t, "settings")) {
        applySettings(d.as<JsonObject>());
    } else if (!strcmp(t, "problemsHad")) {
        problems::had(d["ids"]);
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
    // Connecting holds up this task, and so the dish: seldom enough that it's mostly free (platformio.ini limits each
    // try).
    ws.setReconnectInterval(15'000);
    // A Starlink handover can kill the connection silently: noticed in about 25 s. Two misses, as reaching
    // the dish can hold this task past one.
    ws.enableHeartbeat(15'000, 5'000, 2);
    started = true;
    console.printf("uplink: connecting to %s:%d%s\n", HUB_SERVER_HOST, HUB_SERVER_PORT, HUB_SERVER_TLS ? " (TLS)" : "");
}

void stop() {
    if (!started) return;
    if (open)
        log::warn("server: disconnected (%s)", net::connected() ? "an update is starting" : "no Wi-Fi"),
            downSince = nowMs();
    started = open = welcomed = liveMode = false;  // before disconnect(): its callback mustn't log again
    ws.disconnect();
}
}  // namespace

void begin(const char* resetReason, CommandHandler onCommand, HealthExtras extras) {
    reset = resetReason;
    handleCommand = std::move(onCommand);
    messages::setHealthContext(resetReason, std::move(extras));
    bootId();
}

void run(bool wifi) {
    // Needs the van Wi-Fi and the internet's time this boot (history carries real times; a clock restored
    // after a restart is only trusted once the internet has confirmed it).
    if (!wifi || !clock::verified()) {
        stop();
        sendAnswers();  // to nobody: each says so in the log
        return;
    }
    if (!started) start();
    ws.loop();
    sendAnswers();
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
    if (testWanted.exchange(false)) {
        JsonDocument d;
        d["t"] = "notifyTest";
        sendJson(d);
        log::info("notifications: test asked for from the hub screen");
    }
    sendDay();

    const Millis now = nowMs();
    if (liveMode && now - lastSnap >= kSnapEvery) {
        lastSnap = now;
        send(messages::snapshot("snap"));
    }
    // Everyone hears at once that a press moved on.
    if (requests::version() != pressesSent && lastBeat) {
        pressesSent = requests::version(), lastSnap = now;
        send(messages::snapshot("snap", true));
    }
    // The server's clock: each hour, as ours drifts; each minute until an answer came quickly enough to go by.
    if (now - clockAsked >= (serverClock.known() ? kHour : kMinute)) askClock();
    if (!lastBeat || now - lastBeat >= kBeatEvery) {
        lastBeat = now, pressesSent = requests::version();
        send(messages::snapshot("beat"));
    }
}

void poll() {
    std::deque<Arrival> now;
    {
        std::lock_guard<std::mutex> lock(mu);
        now.swap(arrivals);
    }
    for (const Arrival& a : now) {
        if (!a.settings.empty()) {
            settings::fromServer(a.settings, a.timed);
            continue;
        }
        // The heater's answer comes seconds later (main.cpp).
        handleCommand({a.id, "the server", a.heater, a.fan, a.at, a.made}, [id = a.id](const CommandResult& r) {
            std::lock_guard<std::mutex> lock(mu);
            answers.push_back({id, r});
        });
    }
}

bool connected() { return open && welcomed; }

std::optional<int64_t> serverTime() {
    std::lock_guard<std::mutex> lock(mu);
    return serverClock.theirs(nowMs());
}

bool requestTestNotification() {
    if (!connected()) return false;
    testWanted = true;
    return true;
}
const char* bootId() {
    if (!boot[0]) snprintf(boot, sizeof boot, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    return boot;
}
std::string newCommandId() {
    static std::atomic<uint32_t> made{0};
    return madeId(bootId(), ++made);
}
uint32_t settingsVersion() { return settings::version(); }
bool live() { return connected() && liveMode; }

std::string status() {
    if (!started) return "server off";
    if (!open) return "server connecting";
    return liveMode ? "server live" : "server connected";
}

}  // namespace hub::uplink
