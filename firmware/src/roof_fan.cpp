#include "roof_fan.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_timer.h>

#include <atomic>
#include <mutex>
#include <utility>

#include "clock.h"
#include "console.h"
#include "fan_link.h"
#include "fan_messages.h"
#include "fan_saved.h"
#include "fanlink.h"
#include "gatt.h"
#include "log.h"
#include "longest_waits.h"
#include "secrets.h"
#include "state.h"
#include "uptime.h"

namespace hub {
bool watching();  // main.cpp
}

namespace hub::rooffan {

namespace {
constexpr uint32_t kConnectTimeoutMs = 5000, kAnswerTimeoutMs = 2000;
constexpr Millis kSaveAfter = 5 * kSecond;
constexpr TickType_t kEvery = pdMS_TO_TICKS(50);
// How the buttons are pressed, ms. The pause: 100 and even 50 lost none of 36 presses on the real fan (2026-12-23).
constexpr uint16_t kTap = 150, kPower = 750, kHold = 3500, kPause = 100;
constexpr Millis kReleased = 10 * kMinute;
// The board's current-sense resistor isn't published. Speeds are told apart by comparison with the
// calibration, so only the watts depend on it: to check against the battery's own amps on the real fan.
constexpr double kShuntOhms = 0.010, kShuntStep = 2.5e-6;

std::mutex mu;  // everything down to `stored`
fan::Controller controller;
std::optional<fanlink::Report> latest;  // not yet given to the controller
fanlink::Report last;
Millis heardAt = 0;
int rssi = 0;
uint32_t reports = 0, presses = 0, opens = 0, failures = 0;
std::string lastError;
fan::Saved stored;
Millis savedAt = 0;
fan::LinkKeeper keeper;
Millis askedAt = 0;  // the request being carried out, for the log; 0: none
uint32_t pressesBefore = 0;
Millis cameIn = 0;      // that request, until its first press; 0: nothing to time
std::string askedId;    // the latest request's: what the presses are for
std::mutex publishing;  // one at a time, or an older state could overwrite a newer one and a quick tap count from it

// Ends the task's wait. Not a task notification: the Bluetooth library waits on this task's for a write's reply,
// and takes any as the reply. The real one then crashed the hub (2026-12-24).
SemaphoreHandle_t news = nullptr;
Preferences prefs;
std::atomic<bool> stopped{false};
bool ready = false;

// The connection: this task only, except the notifications.
NimBLEClient* client = nullptr;
NimBLERemoteCharacteristic* ask = nullptr;
std::atomic<bool> isOpen{false};
SemaphoreHandle_t answered = nullptr;
std::atomic<uint8_t> answer{0};
std::atomic<uint32_t> answerNumber{0};

std::optional<double> peakAmps(const fanlink::Report& r) {
    const auto shunt = fanlink::peakShunt(r.peak);
    return shunt ? std::optional(*shunt * kShuntStep / kShuntOhms) : std::nullopt;
}

/// The board said something, or someone asked for something: the task's wait ends at once.
void wake() {
    if (news) xSemaphoreGive(news);
}

void take(const fanlink::Report& r) {
    std::lock_guard<std::mutex> lock(mu);
    latest = last = r, heardAt = nowMs(), reports++;
    wake();  // the next press goes out at once
}

void onTell(NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
    const auto t = fanlink::readTell(d, n);
    if (!t) return;
    if (t->report) return take(*t->report);
    if (t->note) {
        std::string line = fanlink::text(*t->note);
        if (t->note->agoS >= 5) line += " (" + std::to_string(t->note->agoS) + " s ago)";
        return fanlink::warns(*t->note) ? log::warn("fan board: %s", line.c_str())
                                        : log::info("fan board: %s", line.c_str());
    }
    answer = uint8_t(t->result), answerNumber = t->number;
    xSemaphoreGive(answered);
}

const char* resultName(fanlink::Result r) {
    switch (r) {
        case fanlink::Result::ok: return "ok";
        case fanlink::Result::already: return "already done";
        case fanlink::Result::busy: return "its board is busy";
        case fanlink::Result::refused: return "refused";
        case fanlink::Result::signInFirst: return "not signed in";
        case fanlink::Result::wrongSecret: return "wrong secret";
        case fanlink::Result::unreadable: return "its board can't read it";
    }
    return "?";
}

/// Writes one ask and waits for its answer; nothing if none came.
std::optional<fanlink::Result> say(const fanlink::Ask& a) {
    const fanlink::Bytes b = fanlink::write(a);
    xSemaphoreTake(answered, 0);
    if (!ask->writeValue(b.d.data(), b.n, true)) return std::nullopt;
    const TickType_t from = xTaskGetTickCount();
    while (xTaskGetTickCount() - from < pdMS_TO_TICKS(kAnswerTimeoutMs)) {
        if (xSemaphoreTake(answered, pdMS_TO_TICKS(100)) == pdTRUE && answerNumber == a.number)
            return fanlink::Result(answer.load());
    }
    return std::nullopt;
}

/// How long the buttons are pressed. Presses nothing.
std::optional<fanlink::Result> sayTiming() {
    fanlink::Ask timing;
    timing.kind = fanlink::Ask::Kind::timing;
    timing.tap = kTap, timing.power = kPower, timing.hold = kHold, timing.gap = kPause;
    return say(timing);
}

// Test (console "fan stress <n>"): n writes of the timing message, which presses nothing, with the task woken
// every 5 ms as the board's reports wake it. The crashes of 2026-12-23 and 24 came from a report landing
// while a write waited for its reply; this makes that happen all the time. This task only.
std::atomic<int> stressWrites{0};

void stress(int n) {
    esp_timer_handle_t waker = nullptr;
    esp_timer_create_args_t args{};
    args.callback = [](void*) { wake(); };
    args.name = "fan stress";
    if (esp_timer_create(&args, &waker) != ESP_OK) return log::error("fan stress: couldn't start");
    log::info("fan stress: %d writes", n);
    const uint32_t from = millis();
    int done = 0, answeredOk = 0;
    esp_timer_start_periodic(waker, 5000);
    for (; done < n && !stopped && client->isConnected(); done++)
        if (sayTiming() == fanlink::Result::ok) answeredOk++;
    esp_timer_stop(waker);
    esp_timer_delete(waker);
    log::info("fan stress: %d of %d writes done, %d answered (%lu ms)", done, n, answeredOk,
              (unsigned long)(millis() - from));
}

void close() {
    if (!client) return;
    std::lock_guard<std::recursive_mutex> radio(gatt::radio);
    client->disconnect();
    NimBLEDevice::deleteClient(client);
    client = nullptr, ask = nullptr, isOpen = false;
}

/// Connects and signs in, for a press or to keep the connection. Why not, if it didn't work.
const char* open(bool forPress) {
    const Millis wanted = nowMs();
    struct Turn {
        Turn() { gatt::fanConnecting = true; }
        ~Turn() { gatt::fanConnecting = false; }
    } turn;
    std::lock_guard<std::recursive_mutex> radio(gatt::radio);  // one device connecting at a time
    const Millis had = nowMs();
    using Wait = LongestWaits::Kind;
    longestWaits.add(forPress ? Wait::radioPress : Wait::radioReading, had - wanted);
    close();
    if (stopped) return "updating";
    gatt::pauseScan();
    const char* why = [&]() -> const char* {
        client = NimBLEDevice::createClient();
        if (!client) return "no free connection";
        client->setConnectTimeout(kConnectTimeoutMs);
        if (!client->connect(NimBLEAddress(std::string(FAN_MAC), BLE_ADDR_PUBLIC))) return "no connection";
        NimBLERemoteService* s = client->getService(fanlink::kService);
        NimBLERemoteCharacteristic* tell = s ? s->getCharacteristic(fanlink::kTell) : nullptr;
        ask = s ? s->getCharacteristic(fanlink::kAsk) : nullptr;
        if (!tell || !ask) return "its service wasn't found";
        if (!tell->subscribe(true, onTell)) return "subscribe failed";
        const auto secret = fanlink::secretFrom(FAN_SECRET);
        if (!secret) return "no secret in secrets.h";
        fanlink::Ask hello;
        hello.secret = *secret;
        const auto r = say(hello);
        if (!r) return "no answer to the sign-in";
        if (*r != fanlink::Result::ok) return "sign-in refused";
        return sayTiming() == fanlink::Result::ok ? nullptr : "timing refused";  // it forgets when it restarts
    }();
    gatt::resumeScan();
    longestWaits.add(Wait::turn, nowMs() - had);
    if (why) close();
    else isOpen = true;
    return why;
}

/// Someone asked: how it goes, and how long it takes, goes to the log. `mu` is held.
void asking(const std::string& id, Millis now, Millis at) {
    if (askedAt) log::info("cmd %s: cmd %s takes over", askedId.c_str(), id.c_str());
    askedId = id;
    if (controller.view(now).busy) askedAt = now, pressesBefore = presses, cameIn = at;
    else askedAt = cameIn = 0, log::info("cmd %s: fan: nothing to do", id.c_str());
}
/// What a line about the fan's presses starts with: the request's id, or for one of the hub's own (an expired
/// timer, a calibration) just the fan.
std::string about() { return askedAt ? "cmd " + askedId + ": fan" : "fan"; }

void press(const fan::Press& p) {
    fanlink::Ask a;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (const Millis at = std::exchange(cameIn, 0)) longestWaits.add(LongestWaits::Kind::press, nowMs() - at);
    }
    a.kind = fanlink::Ask::Kind::press, a.number = p.number, a.button = uint8_t(p.button);
    const auto r = say(a);
    std::lock_guard<std::mutex> lock(mu);
    presses++;
    if (r != fanlink::Result::ok && r != fanlink::Result::already)
        log::warn("%s: press %lu (button %u): %s", about().c_str(), (unsigned long)p.number, unsigned(p.button),
                  r ? resultName(*r) : "no answer from its board");
    // No answer: it may have happened, so the controller waits for the board's own count to say.
    if (!r) return;
    if (*r == fanlink::Result::ok || *r == fanlink::Result::already) return controller.taken(p.number);
    controller.notSent(p.number, nowMs(), *r == fanlink::Result::busy);
}

/// What a power cut would lose goes to flash at once; the rest within a few seconds.
void save(Millis now) {
    std::string json;
    {
        std::lock_guard<std::mutex> lock(mu);
        const fan::Saved s = controller.saved(now);
        if (!fan::worthSaving(stored, s)) return;
        if (!fan::saveAtOnce(stored, s) && now - savedAt < kSaveAfter) return;
        stored = s, savedAt = now;
        json = fan::toJson(s, clock::epochForUptime(now / kSecond));
    }
    prefs.putString("saved", json.c_str());
}

void publish(Millis now) {
    std::lock_guard<std::mutex> one(publishing);
    fan::View v;
    Millis at;
    {
        std::lock_guard<std::mutex> lock(mu);
        v = controller.view(now), at = heardAt;
    }
    std::lock_guard<std::mutex> lock(stateMu);
    if (v.known) state.fan = v, state.fanAt = at;
    else state.fan.reset(), state.fanAt = 0;
}

/// Listens, decides, connects if needed, presses.
void round() {
    const Millis now = nowMs();
    if (client && isOpen && !client->isConnected()) {
        log::warn("fan: connection lost");
        close();
    }
    fan::Press p;
    bool busy, reachable;
    fan::LinkKeeper::Do next;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (latest && latest->sensor)
            controller.report({latest->millivolts / 1000.0, latest->shunt * kShuntStep / kShuntOhms, latest->autoLight,
                               latest->boot, latest->lastPress, latest->powerCut, peakAmps(*latest)},
                              now);
        latest.reset();
        p = controller.next(now);
        busy = controller.view(now).busy, reachable = controller.view(now).reachable;
        if (askedAt && !busy) {
            const std::string note = controller.view(now).note;
            const double s = (now - askedAt) / 1000.0;
            const auto n = (unsigned long)(presses - pressesBefore);
            if (note.empty()) log::info("%s: done in %.1f s, %lu presses", about().c_str(), s, n);
            else log::warn("%s: gave up after %.1f s, %lu presses: %s", about().c_str(), s, n, note.c_str());
            askedAt = cameIn = 0;
        }
    }
    const bool asked = p.button != fan::Button::none, seen = watching();
    {
        std::lock_guard<std::mutex> lock(mu);
        next = keeper.next(now, isOpen, asked || busy, seen, reachable);
    }
    save(now);  // before it's pressed: a power cut during the press then shows what was under way
    using Do = fan::LinkKeeper::Do;
    switch (next) {
        case Do::open: {
            const uint32_t from = millis();
            if (const char* why = open(asked || busy)) {
                std::lock_guard<std::mutex> lock(mu);
                keeper.failed(nowMs());
                failures++;
                if (lastError != why)
                    log::warn("fan: can't connect: %s (%lu ms)", why, (unsigned long)(millis() - from));
                lastError = why;
            } else {
                std::lock_guard<std::mutex> lock(mu);
                opens++, lastError.clear();
                log::info("fan: connected (%lu ms), number %u", (unsigned long)(millis() - from),
                          client->getConnHandle());
            }
            break;
        }
        case Do::close:
            close();
            log::info("fan: let go");
            break;
        case Do::giveUp: {
            std::lock_guard<std::mutex> lock(mu);
            if (asked) controller.notSent(p.number, now);
            controller.cantConnect(now);
            log::warn("%s: request dropped, can't connect: %s", about().c_str(), lastError.c_str());
            askedAt = cameIn = 0;
            break;
        }
        case Do::nothing: break;
    }
    if (asked) {
        if (isOpen) press(p);
        else {
            std::lock_guard<std::mutex> lock(mu);
            controller.notSent(p.number, nowMs());
        }
    }
    publish(nowMs());
}

void task(void*) {
    while (true) {
        if (const int n = stressWrites.exchange(0); n && isOpen && !stopped) stress(n);
        if (!stopped) round();
        else if (isOpen) close();
        xSemaphoreTake(news, stopped ? pdMS_TO_TICKS(500) : kEvery);  // or as soon as the board says something
    }
}

}  // namespace

void begin() {
    answered = xSemaphoreCreateBinary();
    news = xSemaphoreCreateBinary();
    prefs.begin("fan", false);
    int away = 0;
    if (const auto r = fan::fromJson(prefs.getString("saved", "").c_str())) {
        const uint32_t now = clock::epochForUptime(nowMs() / kSecond);
        if (now && r->epoch && now > r->epoch) away = int(now - r->epoch);
        stored = r->saved;
    }
    controller = fan::Controller(stored, away);
    ready = answered && news && xTaskCreatePinnedToCore(task, "fan", 6 * 1024, nullptr, 1, nullptr, 1) == pdPASS;
    if (!ready) log::error("fan: couldn't start");
}

void heard(const uint8_t* d, size_t n, int signal) {
    if (const auto r = fanlink::readBroadcast(d, n)) {
        take(*r);
        std::lock_guard<std::mutex> lock(mu);
        rssi = signal;
    }
}

uplink::CommandResult command(const std::string& id, const std::string& json, Millis at) {
    uplink::CommandResult r;
    JsonDocument d;
    if (deserializeJson(d, json)) return r.why = "bad command", r;
    const fan::Command c = fan::readCommand(d.as<JsonVariantConst>());
    if (!c.request) return r.why = c.why, r;
    if (!ready) return r.why = "fan-not-responding", r;
    const Millis now = nowMs();
    std::lock_guard<std::mutex> lock(mu);
    const fan::Answer a = controller.request(*c.request, now);
    r.ok = a != fan::Answer::notResponding;
    if (r.ok) asking(id, now, at);
    wake();
    if (!r.ok) r.why = "fan-not-responding";
    JsonDocument card;
    fan::write(card.to<JsonObject>(), controller.view(now));
    serializeJson(card, r.fanJson);
    return r;
}

fan::View ask(const fan::Request& q) {
    const Millis now = nowMs();
    {
        std::lock_guard<std::mutex> lock(mu);
        const std::string id = uplink::newCommandId();
        JsonDocument d;
        fan::write(d.to<JsonObject>(), q);
        std::string json;
        serializeJson(d, json);
        log::info("cmd %s: fan %s from the hub's screen", id.c_str(), json.c_str());
        if (controller.request(q, now) != fan::Answer::notResponding) asking(id, now, now);
        else log::warn("cmd %s: failed: fan-not-responding", id.c_str());
        wake();
    }
    publish(now);
    std::lock_guard<std::mutex> lock(mu);
    return controller.view(now);
}

void stop() {
    stopped = true;
    { std::lock_guard<std::recursive_mutex> radio(gatt::radio); }  // a connection being made: it finishes first
    for (int i = 0; i < 100 && isOpen; i++) delay(50);             // the task lets go of the connection
}

std::string describe() {
    const Millis now = nowMs();
    std::lock_guard<std::mutex> lock(mu);
    const fan::View v = controller.view(now);
    JsonDocument card;
    fan::write(card.to<JsonObject>(), v);
    std::string json;
    serializeJson(card, json);
    char buf[420];
    snprintf(
        buf, sizeof buf,
        "%s, heard %lu times, last %lld s ago at %d dBm: %.2f V, %.1f uV (peak step %u), last press %lu, boot %08lx%s%s; "
        "presses %lu, connects %lu, failed %lu%s%s",
        isOpen                 ? "connected"
        : keeper.released(now) ? "released"
                               : "not connected",
        (unsigned long)reports, heardAt ? (long long)ageS(heardAt, now) : -1LL, rssi, last.millivolts / 1000.0,
        last.shunt * 2.5, last.peak, (unsigned long)last.lastPress, (unsigned long)last.boot,
        last.autoLight ? ", auto light" : "", last.sensor ? "" : ", NO SENSOR", (unsigned long)presses,
        (unsigned long)opens, (unsigned long)failures, lastError.empty() ? "" : ": ", lastError.c_str());
    return std::string(buf) + "\n  " + json;
}

bool handleCommand(const std::string& line) {
    if (line != "fan" && line.rfind("fan ", 0) != 0) return false;
    const std::string rest = line.size() > 4 ? line.substr(4) : "";
    if (rest == "release" || rest == "take") {
        std::lock_guard<std::mutex> lock(mu);
        keeper.release(nowMs(), rest == "take" ? 0 : kReleased);
        console.printf("fan: %s\n", rest == "take" ? "the hub has the board again"
                                                   : "the board is free for 10 minutes (\"fan take\": sooner)");
    } else if (rest == "calibrate") {
        std::lock_guard<std::mutex> lock(mu);
        const bool ok = controller.calibrate(nowMs()) == fan::Answer::accepted;
        console.printf("fan: %s\n", ok ? "calibrating, about a minute" : "not responding");
    } else if (int n; sscanf(rest.c_str(), "stress %d", &n) == 1 && n > 0) {
        if (isOpen) stressWrites = n;
        console.printf("fan: %s\n", isOpen ? "stress test started; the result goes to the log" : "not connected");
    } else if (!rest.empty() && rest[0] == '{') {
        const std::string id = uplink::newCommandId();
        log::info("cmd %s: fan %s from the console", id.c_str(), rest.c_str());
        const auto r = command(id, rest, nowMs());
        console.printf("fan: %s %s %s\n", r.ok ? "ok" : "failed", r.why.c_str(), r.fanJson.c_str());
    } else {
        console.printf("fan: %s\n", describe().c_str());
    }
    return true;
}

}  // namespace hub::rooffan
