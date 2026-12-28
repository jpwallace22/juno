#include "log.h"
#include "ble_link.h"
#include "ble_advert.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>

#include <atomic>
#include <deque>
#include <algorithm>
#include <mutex>
#include <vector>

#include "clock.h"
#include "command_id.h"
#include "config.h"
#include "console.h"
#include "framing.h"
#include "glance.h"
#include "leveling_session.h"
#include "link_session.h"
#include "messages.h"
#include "secrets.h"
#include "history.h"
#include "problem_watch.h"
#include "problems.h"
#include "readings.h"
#include "screen.h"
#include "sensors.h"
#include "settings.h"
#include "state.h"
#include "uptime.h"

// NimBLE's recovery from a phone that drops before its connection is set up (ble_gap.c; no public header).
extern "C" int ble_gap_slave_adv_reattempt(void);

namespace hub::ble {

namespace {
// One base, numbered: service 1, rx 2, tx 3, glance 4 (recorded in docs/MESSAGES.md, "Over Bluetooth").
using advert::kService;
constexpr const char* kRx = "7b2d0002-0e1d-4586-9787-30944a426a07";
constexpr const char* kTx = "7b2d0003-0e1d-4586-9787-30944a426a07";
constexpr const char* kGlance = "7b2d0004-0e1d-4586-9787-30944a426a07";

#ifdef HUB_BENCH
constexpr const char* kName = "Juno Hub Bench";
#else
constexpr const char* kName = "Juno Hub";
#endif

constexpr size_t kMaxClients = 2;
constexpr Millis kSnapEvery = 5 * kSecond;
constexpr Millis kSignalEvery = 2 * kSecond;

struct Client {
    uint16_t handle{};
    Millis connectedAt;
    LinkSession session{APP_TOKEN};
    framing::Reassembler rx;
    uint8_t nextNumber = 0;
    Millis lastSnap = 0;
    uint32_t problemsUpTo = 0;       // the newest problem change this client has (the Bluetooth backup)
    int8_t signal = 0, weakest = 0;  // dBm, as the hub hears it (0: not read yet)
    Millis longestSend = 0;          // the longest one message to it held the main loop
    bool glanced = false;            // read the glance

    /// Who it is, for the log: only an app that signs in says.
    std::string name() const {
        if (!session.client().empty()) return session.client();
        return glanced ? "a glance, no sign-in" : "never signed in";
    }
};

std::mutex mu;  // clients and inbox: written from the NimBLE task, read from the loop
std::vector<Client> clientList;
struct Arrived {
    uint16_t handle = 0;
    std::string json;
    Millis at = 0;
};
std::deque<Arrived> inbox;            // whole messages, waiting for the loop
std::atomic<bool> testWanted{false};  // the hub screen asked for a test notification (sent from the loop)

NimBLEServer* server = nullptr;
NimBLECharacteristic *txChar = nullptr, *glanceChar = nullptr;
uplink::CommandHandler handleCommand;
LevelingSession leveling;  // the loop only

Client* find(uint16_t handle) {
    for (auto& c : clientList)
        if (c.handle == handle) return &c;
    return nullptr;
}

/// NimBLE's `msys_1` pool, which every message and reply comes from: how many buffers, and the fewest ever free. Not
/// os_msys_num_free(): that adds the second pool, which they never use.
struct Buffers {
    int total = 0, fewest = 0;
};
Buffers buffers() {
    os_mempool_info info;
    for (os_mempool* p = os_mempool_info_get_next(nullptr, &info); p; p = os_mempool_info_get_next(p, &info))
        if (!strcmp(info.omi_name, "msys_1")) return {info.omi_num_blocks, info.omi_min_free};
    return {};
}

/// Sends one message to one client as notifications on `tx`. Called from the loop only, without
/// holding `mu` (a notification can wait on the NimBLE task, which takes `mu` in its callbacks).
void send(uint16_t handle, uint8_t number, const std::string& json) {
    const uint16_t mtu = server->getPeerMTU(handle);
    const auto chunks = framing::split(number, json, mtu > 3 ? mtu - 3 : 20);
    if (chunks.empty()) return void(log::error("ble: message too big to send (%u bytes)", unsigned(json.size())));
    const Millis started = nowMs();
    for (const auto& c : chunks) {
        // The stack queues a handful of notifications; if it's full, give it a moment.
        int tries = 0;
        while (!txChar->notify(c.data(), c.size(), handle) && ++tries < 20) delay(10);
        if (tries >= 20) {
            log::warn("ble: notify failed, message dropped");
            break;
        }
    }
    std::lock_guard<std::mutex> lock(mu);
    if (Client* c = find(handle)) c->longestSend = std::max(c->longestSend, nowMs() - started);
}

uint8_t nextNumber(uint16_t handle) {
    std::lock_guard<std::mutex> lock(mu);
    Client* c = find(handle);
    return c ? c->nextNumber++ : 0;
}

/// A heater command's answer comes seconds after it was asked for: the app may have gone by then.
void sendAnswer(uint16_t handle, const std::string& id, const uplink::CommandResult& r) {
    {
        std::lock_guard<std::mutex> lock(mu);
        const Client* c = find(handle);
        if (!c || !c->session.authed())
            return log::warn("cmd %s: the app is gone, so it doesn't get the answer", shortId(id).c_str());
    }
    JsonDocument a;
    a["t"] = "ack";
    a["id"] = id;
    a["ok"] = r.ok;
    if (!r.why.empty()) a["why"] = r.why;
    if (!r.heaterJson.empty()) a["heater"] = serialized(r.heaterJson);
    if (!r.fanJson.empty()) a["fan"] = serialized(r.fanJson);
    std::string out;
    serializeJson(a, out);
    send(handle, nextNumber(handle), out);
}

std::string snapJson() {
    JsonDocument d;
    d["t"] = "snap";
    d["at"] = uint32_t(clock::synced() ? time(nullptr) : 0);
    messages::buildSnapshot(d["s"].to<JsonObject>());
    messages::buildHealth(d["h"].to<JsonObject>());
    std::string out;
    serializeJson(d, out);
    return out;
}

std::string settingsJson() {
    JsonDocument d;
    deserializeJson(d, settings::json());
    d["t"] = "settings";
    std::string out;
    serializeJson(d, out);
    return out;
}

std::string dayJson() {
    JsonDocument d;
    d["t"] = "day";
    messages::buildDay(d.as<JsonObject>());
    std::string out;
    serializeJson(d, out);
    return out;
}

/// The Bluetooth backup (docs/NOTIFICATIONS.md): while the server is out of reach (Starlink off),
/// problem changes it doesn't have go to the signed-in phone, which shows them itself and says so
/// (`told`). Only the phone (the watch mirrors its notifications); with the offline catch-up rule; with
/// the hub's boot id, so the phone names the notification as the push would.
void sendProblemBackup() {
    if (uplink::connected()) return;                    // push handles it
    std::vector<std::pair<uint16_t, uint32_t>> phones;  // handle, problems it has
    {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& c : clientList)
            if (c.session.authed() && c.session.client() == "phone") phones.push_back({c.handle, c.problemsUpTo});
    }
    for (auto [handle, upTo] : phones) {
        const uint32_t from = std::max(upTo, uplink::problemsSentUpTo());
        std::vector<problems::Queued> unsent;  // oldest first
        for (size_t back = problems::count(); back-- > 0;) {
            problems::Queued q;
            if (problems::at(back, q) && q.id > from) unsent.push_back(q);
        }
        if (unsent.empty()) continue;
        std::vector<Unsent> pending;
        for (const auto& q : unsent) pending.push_back({q.episode, ProblemChange::Type(q.type)});
        const std::vector<bool> keep = catchUp(pending);
        JsonDocument d;
        d["t"] = "problems";
        d["boot"] = uplink::bootId();
        JsonArray changes = d["changes"].to<JsonArray>();
        for (size_t i = 0; i < unsent.size(); i++)
            if (keep[i]) problems::toJson(unsent[i], changes.add<JsonObject>());
        if (changes.size()) {
            std::string out;
            serializeJson(d, out);
            send(handle, nextNumber(handle), out);
            log::info("ble: %u problem change(s) to the phone (Starlink off)", unsigned(changes.size()));
        }
        std::lock_guard<std::mutex> lock(mu);
        if (Client* c = find(handle)) c->problemsUpTo = unsent.back().id;
    }
}

/// The test notification over Bluetooth: worded as the server words it, episode 0 (real ones start at
/// 1, so the phone's `told` for it is dropped).
void sendTestBackup() {
    if (!testWanted.exchange(false)) return;
    std::vector<uint16_t> phones;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& c : clientList)
            if (c.session.authed() && c.session.client() == "phone") phones.push_back(c.handle);
    }
    JsonDocument d;
    d["t"] = "problems";
    d["boot"] = uplink::bootId();
    JsonObject c = d["changes"].to<JsonArray>().add<JsonObject>();
    c["id"] = 0;
    c["episode"] = 0;
    c["type"] = "started";
    c["key"] = "test";
    c["title"] = "Juno";
    c["tap"] = "hub";
    c["level"] = "normal";
    c["text"] = "Test notification from Juno";
    c["at"] = uint32_t(time(nullptr));
    std::string out;
    serializeJson(d, out);
    for (uint16_t h : phones) send(h, nextNumber(h), out);
    log::info("notifications: test sent over Bluetooth to %u phone(s) (server out of reach)", unsigned(phones.size()));
}

std::string problemKindsJson() {
    JsonDocument d;
    d["t"] = "problemKinds";
    problems::catalogue(d["kinds"].to<JsonArray>());
    std::string out;
    serializeJson(d, out);
    return out;
}

std::string levelingNow(const LevelPage& p) {
    return levelingMessage(leveling.id(), p, int(readings::freshFor(readings::Device::tilt) / kSecond));
}

/// An app starts, picks up or stops leveling: always answered at once, so it knows whether the press worked.
void askLeveling(uint16_t handle, const LinkSession::Leveling& l, const std::string& who) {
    using L = LinkSession::Leveling;
    if (l.ask == L::start) {
        leveling.start(l.id, nowMs());
        screen::leveling(true);
        log::info("leveling: started (%s over Bluetooth)", who.c_str());
    } else if (l.ask == L::stop && leveling.stop(l.id)) {
        screen::leveling(false);
        log::info("leveling: stopped (%s), %s", who.c_str(), leveling.summary(nowMs()).c_str());
    }
    if (l.id.empty()) return;  // only saying that it isn't leveling
    const bool on = l.ask != L::stop && leveling.resume(l.id);
    send(handle, nextNumber(handle), on ? levelingNow(sensors::levelPage()) : levelingOver(l.id, leveling.why(l.id)));
}

/// Each new tilt reading (once a second) to the apps that asked, until it ends.
void sendLeveling() {
    if (!leveling.on()) return;
    static Millis sentTilt = 0;
    Millis tiltAt;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        tiltAt = state.tiltAt;
    }
    const bool reading = tiltAt != sentTilt;
    sentTilt = tiltAt;
    const LevelPage p = reading ? sensors::levelPage() : LevelPage{};
    const bool over = leveling.update(nowMs(), reading ? std::optional(p.headLevel && p.endsLevel) : std::nullopt);
    if (!over && !reading) return;
    std::vector<uint16_t> to;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& c : clientList)
            if (c.session.leveling()) to.push_back(c.handle);
    }
    if (over) {
        screen::leveling(false);
        const bool level = leveling.why(leveling.id()) == std::string("level");
        log::info("leveling: ended (%s), %s", level ? "level for 2 min" : "30 min is the most",
                  leveling.summary(nowMs()).c_str());
    }
    if (to.empty()) return;
    const std::string json = over ? levelingOver(leveling.id(), leveling.why(leveling.id())) : levelingNow(p);
    for (uint16_t h : to) send(h, nextNumber(h), json);
    if (over) return;
    if (const Millis gap = leveling.sent(nowMs()); gap > 3 * kSecond)
        log::info("leveling: %.1f s without a reading", double(gap) / kSecond);
}

std::string welcomeJson() {
    JsonDocument d;
    d["t"] = "welcome";
    d["fw"] = messages::kFirmware;
    d["boot"] = uplink::bootId();
    d["cfg"] = uplink::settingsVersion();
    std::string out;
    serializeJson(d, out);
    return out;
}

// ---- NimBLE callbacks (NimBLE task)

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
        size_t n;
        {
            std::lock_guard<std::mutex> lock(mu);
            clientList.push_back(Client{info.getConnHandle(), nowMs()});
            n = clientList.size();
        }
        log::info("ble: client connected (%u of %u), number %u", unsigned(n), unsigned(kMaxClients),
                  info.getConnHandle());
        if (n < kMaxClients) NimBLEDevice::startAdvertising();  // room for one more
    }
    void onConnParamsUpdate(NimBLEConnInfo& info) override {
        log::info("ble: client number %u: every %u ms, lost after %u ms", info.getConnHandle(),
                  unsigned(info.getConnInterval() * 5 / 4), unsigned(info.getConnTimeout() * 10));
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int reason) override {
        int signal = 0, weakest = 0;
        Millis longest = 0;
        std::string who = "?";
        {
            std::lock_guard<std::mutex> lock(mu);
            for (auto it = clientList.begin(); it != clientList.end(); ++it)
                if (it->handle == info.getConnHandle()) {
                    signal = it->signal, weakest = it->weakest, longest = it->longestSend, who = it->name();
                    clientList.erase(it);
                    break;
                }
        }
        const Buffers b = buffers();
        log::info(
            "ble: client number %u (%s) disconnected (reason 0x%x), signal %d dBm, weakest %d; a send took up to %lld "
            "ms, buffers down to %d of %d",
            info.getConnHandle(), who.c_str(), reason, signal, weakest, (long long)longest, b.fewest, b.total);
        // advertiseOnDisconnect restarts advertising
    }
} serverCallbacks;

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
        const NimBLEAttValue v = ch->getValue();
        std::lock_guard<std::mutex> lock(mu);
        Client* c = find(info.getConnHandle());
        if (!c) return;
        std::string msg;
        switch (c->rx.add(v.data(), v.size(), msg)) {
            case framing::Reassembler::Result::done: inbox.push_back({c->handle, std::move(msg), nowMs()}); break;
            case framing::Reassembler::Result::dropped: log::warn("ble: bad chunk, message dropped"); break;
            default: break;
        }
    }
} rxCallbacks;

class GlanceCallbacks : public NimBLECharacteristicCallbacks {
    void onRead(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
        {
            std::lock_guard<std::mutex> lock(mu);
            if (Client* c = find(info.getConnHandle())) c->glanced = true;
        }
        VanState v;
        {
            std::lock_guard<std::mutex> lock(stateMu);
            v = state;
        }
        GlanceFlags f;
        f.serverConnected = uplink::connected();
        f.watching = hub::watching();
        const auto b = encodeGlance(v, nowMs(), clock::synced() ? uint32_t(time(nullptr)) : 0, f, settings::tank());
        ch->setValue(b.data(), b.size());
    }
} glanceCallbacks;

/// Notes how strongly the hub hears each client, for the line logged when it goes. Called from the loop, without
/// holding `mu` while the radio is asked.
void readSignals() {
    static Millis last = 0;
    if (nowMs() - last < kSignalEvery) return;
    last = nowMs();
    std::vector<uint16_t> handles;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& c : clientList) handles.push_back(c.handle);
    }
    for (uint16_t h : handles) {
        int8_t dBm = 0;
        if (ble_gap_conn_rssi(h, &dBm) != 0 || dBm >= 0) continue;
        std::lock_guard<std::mutex> lock(mu);
        if (Client* c = find(h)) c->signal = dBm, c->weakest = std::min(c->weakest, dBm);
    }
}
}  // namespace

void begin(uplink::CommandHandler onCommand) {
    handleCommand = std::move(onCommand);
    NimBLEDevice::setMTU(517);
    server = NimBLEDevice::createServer();
    server->setCallbacks(&serverCallbacks);
    server->advertiseOnDisconnect(true);

    NimBLEService* svc = server->createService(kService);
    NimBLECharacteristic* rx = svc->createCharacteristic(kRx, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR, 512);
    rx->setCallbacks(&rxCallbacks);
    txChar = svc->createCharacteristic(kTx, NIMBLE_PROPERTY::NOTIFY, 514);
    glanceChar = svc->createCharacteristic(kGlance, NIMBLE_PROPERTY::READ, kGlanceSize);
    glanceChar->setCallbacks(&glanceCallbacks);
    server->start();

    // The 128-bit service UUID fills most of the 31-byte advertisement; the name goes in the scan
    // response.
    // First the library's own saved copy, which it rebuilds the broadcast from after a failed connection
    // (ble_advert.h); then the same through NimBLE-Arduino, which would otherwise start with its default.
    const ble_hs_adv_fields saved = advert::fields();
    if (const int rc = ble_gap_adv_set_fields(&saved))
        log::error("ble: the broadcast's saved copy wasn't set (%d)", rc);
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    NimBLEAdvertisementData ad, sr;
    ad.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    ad.setCompleteServices(NimBLEUUID(kService));
    sr.setName(kName);
    adv->setAdvertisementData(ad);
    adv->setScanResponseData(sr);
    adv->start();
    console.printf("ble: advertising as \"%s\" (Bluetooth connections: up to %d)\n", kName,
                   CONFIG_BT_NIMBLE_MAX_CONNECTIONS);
}

void poll() {
    readSignals();
    // Messages that arrived since the last poll.
    std::deque<Arrived> todo;
    {
        std::lock_guard<std::mutex> lock(mu);
        todo.swap(inbox);
    }
    for (auto& [handle, json, at] : todo) {
        LinkSession::Reply r;
        {
            std::lock_guard<std::mutex> lock(mu);
            Client* c = find(handle);
            if (!c) continue;
            r = c->session.onMessage(json);
            if (r.welcome) c->lastSnap = nowMs();
        }
        if (!r.note.empty()) log::info("ble: %s", r.note.c_str());
        if (!r.immediate.empty()) send(handle, nextNumber(handle), r.immediate);
        if (r.welcome) {
            send(handle, nextNumber(handle), welcomeJson());
            send(handle, nextNumber(handle), settingsJson());
            send(handle, nextNumber(handle), snapJson());
            if (history::dayVersion()) send(handle, nextNumber(handle), dayJson());
            send(handle, nextNumber(handle), problemKindsJson());
        }
        if (!r.settings.empty()) {
            std::string by = "Juno (";
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(handle)) by += c->session.client();
            }
            settings::edit(r.settings, (by + ")").c_str());  // everyone gets the result below
        }
        if (r.leveling.ask != LinkSession::Leveling::none) {
            std::string who = "an app";
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(handle)) who = "the " + c->session.client();
            }
            askLeveling(handle, r.leveling, who);
        }
        if (r.told > 0) {  // 0: the test notification
            std::string install;
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(handle)) install = c->session.install();
            }
            problems::told(uint32_t(r.told), install);
        }
        if (r.runCommand) {
            uplink::Command command{r.commandId, "Bluetooth", r.heater, r.fan, at};
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(handle)) command.from = "the " + c->session.client() + " over Bluetooth";
            }
            handleCommand(command, [to = handle, id = r.commandId](const uplink::CommandResult& res) {
                sendAnswer(to, id, res);
            });
        }
    }

    sendLeveling();

    // Settings changed (here, the console or the server): every signed-in client gets them.
    static uint32_t sentVersion = UINT32_MAX;
    if (sentVersion == UINT32_MAX) sentVersion = settings::version();
    if (settings::version() != sentVersion) {
        sentVersion = settings::version();
        std::vector<uint16_t> to;
        {
            std::lock_guard<std::mutex> lock(mu);
            for (auto& c : clientList)
                if (c.session.authed()) to.push_back(c.handle);
        }
        const std::string json = settingsJson();
        for (uint16_t h : to) send(h, nextNumber(h), json);
    }

    sendProblemBackup();
    sendTestBackup();

    // The day series changed (each minute): every signed-in client gets it.
    static uint32_t daySent = UINT32_MAX;
    if (const uint32_t v = history::dayVersion(); v != daySent && v) {
        daySent = v;
        std::vector<uint16_t> to;
        {
            std::lock_guard<std::mutex> lock(mu);
            for (auto& c : clientList)
                if (c.session.authed()) to.push_back(c.handle);
        }
        if (!to.empty()) {
            const std::string json = dayJson();
            for (uint16_t h : to) send(h, nextNumber(h), json);
        }
    }

    // Snapshots every 5 s to each client that wants them.
    std::vector<uint16_t> due;
    {
        std::lock_guard<std::mutex> lock(mu);
        const Millis now = nowMs();
        for (auto& c : clientList)
            if (c.session.live() && now - c.lastSnap >= kSnapEvery) {
                c.lastSnap = now;
                due.push_back(c.handle);
            }
    }
    if (!due.empty()) {
        const std::string snap = snapJson();
        for (uint16_t h : due) send(h, nextNumber(h), snap);
    }
}

void testRetry() {
    const int rc = ble_gap_slave_adv_reattempt();
    log::info("ble: broadcast rebuilt as after a failed connection (%d); check: task hub:check-bluetooth", rc);
}

int clients() {
    std::lock_guard<std::mutex> lock(mu);
    return int(clientList.size());
}

bool requestTestNotification() {
    {
        std::lock_guard<std::mutex> lock(mu);
        bool phone = false;
        for (auto& c : clientList)
            if (c.session.authed() && c.session.client() == "phone") phone = true;
        if (!phone) return false;
    }
    testWanted = true;
    return true;
}

bool watching() {
    std::lock_guard<std::mutex> lock(mu);
    for (const auto& c : clientList)
        if (c.session.live()) return true;
    return false;
}

std::string watchers() {
    std::lock_guard<std::mutex> lock(mu);
    std::string out;
    for (const auto& c : clientList)
        if (c.session.live()) out += (out.empty() ? "" : ", ") + c.name() + " over Bluetooth";
    return out;
}

std::string describe() {
    std::lock_guard<std::mutex> lock(mu);
    if (clientList.empty()) return "no app clients";
    std::string out;
    char buf[120];
    for (const auto& c : clientList) {
        int8_t rssi = 0;
        ble_gap_conn_rssi(c.handle, &rssi);
        snprintf(buf, sizeof buf, "%s%s, %s, MTU %u, %d dBm, %lld s", out.empty() ? "" : "\n  ",
                 c.session.client().empty() ? "not signed in" : c.session.client().c_str(),
                 c.session.live() ? "live" : "not live", unsigned(server->getPeerMTU(c.handle)), rssi,
                 (long long)((nowMs() - c.connectedAt) / kSecond));
        out += buf;
    }
    return out;
}

}  // namespace hub::ble
