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
#include "outbox.h"
#include "secrets.h"
#include "history.h"
#include "problem_watch.h"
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
// A phone that takes nothing for this long is let go: by now its app has given up on Bluetooth and moved to the server.
constexpr Millis kStuckAfter = 10 * kSecond;
constexpr int kKeepFree = 8;  // of NimBLE's buffers, for its own messages and what the phones write

struct Client {
    uint32_t serial = 0;  // who it is to the loop: a handle is used again
    uint16_t handle{};
    Millis connectedAt = 0;
    LinkSession session{APP_TOKEN};
    framing::Reassembler rx;
    uint8_t nextNumber = 0;
    Millis lastSnap = 0;
    Outbox out;
    ShownById shown;                 // the problems it was sent (the Bluetooth backup)
    std::optional<ShownById> next;   // the same, once those in `out` have gone
    int8_t signal = 0, weakest = 0;  // dBm, as the hub hears it (0: not read yet)
    bool lettingGo = false;          // it took nothing for too long
    bool glanced = false;            // read the glance

    /// Who it is, for the log: only an app that signs in says.
    std::string name() const {
        if (!session.client().empty()) return session.client();
        return glanced ? "a glance, no sign-in" : "never signed in";
    }
};

std::mutex mu;  // clients and inbox: written from the NimBLE task, read from the loop
std::vector<Client> clientList;
uint32_t lastSerial = 0;
struct Arrived {
    uint32_t serial = 0;
    std::string json;
    Millis at = 0;
};
std::deque<Arrived> inbox;            // whole messages, waiting for the loop
std::atomic<bool> testWanted{false};  // the hub screen asked for a test notification (sent from the loop)

NimBLEServer* server = nullptr;
NimBLECharacteristic *txChar = nullptr, *glanceChar = nullptr;
uplink::CommandHandler handleCommand;
LevelingSession leveling;  // the loop only

Client* find(uint32_t serial) {
    for (auto& c : clientList)
        if (c.serial == serial) return &c;
    return nullptr;
}
/// For NimBLE's callbacks, which know only the connection.
Client* onHandle(uint16_t handle) {
    for (auto& c : clientList)
        if (c.handle == handle) return &c;
    return nullptr;
}

/// NimBLE's `msys_1` pool, which every message and reply comes from: how many buffers, how many are free and the fewest ever, and their size. Not
/// os_msys_num_free(): that adds the second pool, which they never use.
struct Buffers {
    int total = 0, free = 0, fewest = 0, size = 0;
};
Buffers buffers() {
    os_mempool_info info;
    for (os_mempool* p = os_mempool_info_get_next(nullptr, &info); p; p = os_mempool_info_get_next(p, &info))
        if (!strcmp(info.omi_name, "msys_1"))
            return {info.omi_num_blocks, info.omi_num_free, info.omi_min_free, int(info.omi_block_size)};
    return {};
}

/// Adds a written message to what one client is owed. False if it has gone.
bool owe(uint32_t serial, Outbox::What what, std::string json) {
    std::lock_guard<std::mutex> lock(mu);
    Client* c = find(serial);
    if (c) c->out.add(what, std::move(json));
    return c;
}

/// A heater command's answer comes seconds after it was asked for: the app may have gone by then.
void sendAnswer(uint32_t serial, const std::string& id, const uplink::CommandResult& r) {
    JsonDocument a;
    a["t"] = "ack";
    a["id"] = id;
    a["ok"] = r.ok;
    if (!r.why.empty()) a["why"] = r.why;
    if (!r.heaterJson.empty()) a["heater"] = serialized(r.heaterJson);
    if (!r.fanJson.empty()) a["fan"] = serialized(r.fanJson);
    std::string out;
    serializeJson(a, out);
    if (!owe(serial, Outbox::What::answer, std::move(out)))
        log::warn("cmd %s: the app is gone, so it doesn't get the answer", shortId(id).c_str());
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

/// The Bluetooth backup (docs/NOTIFICATIONS.md): while the server is out of reach (Starlink off), problems it hasn't heard of
/// go to the signed-in phone, which shows them itself and says so (`told`). Only the phone (the watch mirrors its
/// notifications).
void oweProblems() {
    struct Phone {
        uint32_t serial = 0;
        std::string install;
        ShownById shown;
    };
    std::vector<Phone> phones;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& c : clientList)
            if (c.session.authed() && c.session.client() == "phone" && !c.next && !c.out.sending())
                phones.push_back({c.serial, c.session.install(), c.shown});
    }
    for (auto& p : phones) {
        std::vector<std::string> messages = problems::forPhone(p.install, p.shown, uplink::connected());
        if (messages.empty()) continue;
        std::lock_guard<std::mutex> lock(mu);
        Client* c = find(p.serial);
        if (!c) continue;
        for (auto& m : messages) c->out.add(Outbox::What::problems, std::move(m));
        c->next = std::move(p.shown);
    }
}

/// The problem a phone says it showed. An older app gives only the episode: it's one of those it was sent.
std::string shownId(const LinkSession::Reply& r, const ShownById& shown) {
    if (!r.toldId.empty()) return r.toldId;
    const std::string end = "." + std::to_string(r.told);
    if (const std::string here = uplink::bootId() + end; shown.count(here)) return here;
    for (const auto& [id, what] : shown)
        if (id.size() > end.size() && id.compare(id.size() - end.size(), end.size(), end) == 0) return id;
    return "";
}

/// The test notification over Bluetooth: worded as the server words it, episode 0 (real ones start at
/// 1, so the phone's `told` for it is dropped).
void sendTestBackup() {
    if (!testWanted.exchange(false)) return;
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
    unsigned phones = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& c : clientList)
            if (c.session.authed() && c.session.client() == "phone") c.out.add(Outbox::What::problems, out), phones++;
    }
    log::info("notifications: test for %u phone(s) over Bluetooth (server out of reach)", phones);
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
void askLeveling(uint32_t serial, const LinkSession::Leveling& l, const std::string& who) {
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
    owe(serial, Outbox::What::leveling,
        on ? levelingNow(sensors::levelPage()) : levelingOver(l.id, leveling.why(l.id)));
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
    if (over) {
        screen::leveling(false);
        const bool level = leveling.why(leveling.id()) == std::string("level");
        log::info("leveling: ended (%s), %s", level ? "level for 2 min" : "30 min is the most",
                  leveling.summary(nowMs()).c_str());
    }
    const std::string json = over ? levelingOver(leveling.id(), leveling.why(leveling.id())) : levelingNow(p);
    bool any = false;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& c : clientList)
            if (c.session.leveling()) c.out.add(Outbox::What::leveling, json), any = true;
    }
    if (over || !any) return;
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

// ---- Sending: a chunk at a time, while there's room, so a phone at the edge of range holds up nobody

/// One that's written when its turn comes.
std::string write(Outbox::What what) {
    switch (what) {
        case Outbox::What::snapshot: return snapJson();
        case Outbox::What::settings: return settingsJson();
        case Outbox::What::day: return dayJson();
        case Outbox::What::kinds: return problemKindsJson();
        default: return "";
    }
}

/// Begins the next message a client is owed, if it's between two. Written and split without holding `mu`: the NimBLE
/// task takes that in its callbacks.
void beginNext(uint32_t serial) {
    std::optional<Outbox::Next> next;
    uint16_t handle = 0;
    uint8_t number = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        Client* c = find(serial);
        if (!c || !(next = c->out.next())) return;
        handle = c->handle, number = c->nextNumber++;
    }
    if (next->json.empty()) next->json = write(next->what);
    const uint16_t mtu = server->getPeerMTU(handle);
    auto chunks = framing::split(number, next->json, mtu > 3 ? mtu - 3 : 20);
    if (chunks.empty()) log::error("ble: message too big to send (%u bytes)", unsigned(next->json.size()));
    std::lock_guard<std::mutex> lock(mu);
    Client* c = find(serial);
    if (!c) return;
    // Too big, and always will be: it counts as shown, or the phone would hear of no other problem.
    if (chunks.empty() && c->next && !c->out.waiting(Outbox::What::problems))
        c->shown = *std::exchange(c->next, std::nullopt);
    c->out.begin(next->what, std::move(chunks), nowMs());
}

/// Whether NimBLE has the buffers for a chunk, and enough left over.
bool room(size_t bytes) {
    const Buffers b = buffers();
    constexpr int kHeaders = 40;  // in each buffer, at most: its own and the packet's
    return b.size > kHeaders && b.free >= int(bytes) / (b.size - kHeaders) + 1 + kKeepFree;
}

/// The problems a phone was owed have gone to it: it's been shown them.
void problemsWent(const std::string& install, const ShownById& shown) {
    problems::sentToPhone(install, shown);
    log::info("ble: problems to the phone (%s)", uplink::connected() ? "over by now" : "Starlink off");
}

/// Sends one client one chunk. False: it has nothing to send, or there's no room now.
bool sendChunk(uint32_t serial) {
    beginNext(serial);
    std::vector<uint8_t> chunk;
    uint16_t handle = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        const Client* c = find(serial);
        if (!c || c->lettingGo || !c->out.sending()) return false;
        chunk = c->out.chunk(), handle = c->handle;
    }
    if (!room(chunk.size()) || !txChar->notify(chunk.data(), chunk.size(), handle)) return false;
    std::optional<ShownById> shown;
    std::string install;
    {
        std::lock_guard<std::mutex> lock(mu);
        Client* c = find(serial);
        if (!c) return false;
        if (c->out.took(nowMs()) == Outbox::What::problems && !c->out.waiting(Outbox::What::problems) && c->next) {
            shown = c->shown = *std::exchange(c->next, std::nullopt);
            install = c->session.install();
        }
    }
    if (shown) problemsWent(install, *shown);
    return true;
}

/// Lets go of a phone that has taken nothing for too long, one at a time: the buffers it holds may be what the other is
/// waiting for.
void letGoOfStuck() {
    uint16_t handle = 0;
    std::string who;
    {
        std::lock_guard<std::mutex> lock(mu);
        const Millis now = nowMs();
        Client* worst = nullptr;
        for (auto& c : clientList)
            if (!c.lettingGo && (!worst || c.out.stuckFor(now) > worst->out.stuckFor(now))) worst = &c;
        if (!worst || worst->out.stuckFor(now) < kStuckAfter) return;
        for (auto& c : clientList) c.out.unstick(now);
        worst->lettingGo = true;
        handle = worst->handle, who = worst->name();
    }
    log::warn("ble: client number %u (%s) took nothing for %d s: letting go", handle, who.c_str(),
              int(kStuckAfter / kSecond));
    server->disconnect(handle);
}

void sendAll() {
    std::vector<uint32_t> all;
    {
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& c : clientList) all.push_back(c.serial);
    }
    // One chunk each in turn, so neither takes all the room.
    for (bool any = true; any;) {
        any = false;
        for (const uint32_t serial : all) any |= sendChunk(serial);
    }
    letGoOfStuck();
}

/// Every signed-in client gets the newest of this, when its turn comes.
void everyoneWants(Outbox::What what) {
    std::lock_guard<std::mutex> lock(mu);
    for (auto& c : clientList)
        if (c.session.authed()) c.out.want(what);
}

// ---- NimBLE callbacks (NimBLE task)

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
        size_t n;
        {
            std::lock_guard<std::mutex> lock(mu);
            Client c;
            c.serial = ++lastSerial, c.handle = info.getConnHandle(), c.connectedAt = nowMs();
            clientList.push_back(std::move(c));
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
        size_t unanswered = 0;
        std::string who = "?";
        {
            std::lock_guard<std::mutex> lock(mu);
            for (auto it = clientList.begin(); it != clientList.end(); ++it)
                if (it->handle == info.getConnHandle()) {
                    signal = it->signal, weakest = it->weakest, longest = it->out.longest(), who = it->name();
                    unanswered = it->out.waiting(Outbox::What::answer);
                    clientList.erase(it);
                    break;
                }
        }
        const Buffers b = buffers();
        log::info(
            "ble: client number %u (%s) disconnected (reason 0x%x), signal %d dBm, weakest %d; a message took up to %lld "
            "ms, buffers down to %d of %d",
            info.getConnHandle(), who.c_str(), reason, signal, weakest, (long long)longest, b.fewest, b.total);
        if (unanswered) log::warn("ble: it went without the answers to %u commands", unsigned(unanswered));
        // advertiseOnDisconnect restarts advertising
    }
} serverCallbacks;

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
        const NimBLEAttValue v = ch->getValue();
        std::lock_guard<std::mutex> lock(mu);
        Client* c = onHandle(info.getConnHandle());
        if (!c) return;
        std::string msg;
        switch (c->rx.add(v.data(), v.size(), msg)) {
            case framing::Reassembler::Result::done: inbox.push_back({c->serial, std::move(msg), nowMs()}); break;
            case framing::Reassembler::Result::dropped: log::warn("ble: bad chunk, message dropped"); break;
            default: break;
        }
    }
} rxCallbacks;

class GlanceCallbacks : public NimBLECharacteristicCallbacks {
    void onRead(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
        {
            std::lock_guard<std::mutex> lock(mu);
            if (Client* c = onHandle(info.getConnHandle())) c->glanced = true;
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
        if (Client* c = onHandle(h)) c->signal = dBm, c->weakest = std::min(c->weakest, dBm);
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
    for (auto& [serial, json, at] : todo) {
        LinkSession::Reply r;
        {
            std::lock_guard<std::mutex> lock(mu);
            Client* c = find(serial);
            if (!c) continue;
            r = c->session.onMessage(json);
            if (r.welcome) c->lastSnap = nowMs();
        }
        if (!r.note.empty()) log::info("ble: %s", r.note.c_str());
        if (!r.immediate.empty()) owe(serial, Outbox::What::reply, r.immediate);
        if (r.welcome) {
            const std::string welcome = welcomeJson();
            std::lock_guard<std::mutex> lock(mu);
            if (Client* c = find(serial)) {
                c->out.add(Outbox::What::reply, welcome);
                for (const auto what : {Outbox::What::snapshot, Outbox::What::settings, Outbox::What::kinds})
                    c->out.want(what);
                if (history::dayVersion()) c->out.want(Outbox::What::day);
            }
        }
        if (!r.settings.empty()) {
            std::string by = "Juno (";
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(serial)) by += c->session.client();
            }
            settings::edit(r.settings, (by + ")").c_str());  // everyone gets the result below
        }
        if (r.leveling.ask != LinkSession::Leveling::none) {
            std::string who = "an app";
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(serial)) who = "the " + c->session.client();
            }
            askLeveling(serial, r.leveling, who);
        }
        if (r.told > 0) {  // 0: the test notification
            std::string install, id;
            Shown what;
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(serial)) {
                    install = c->session.install(), id = shownId(r, c->shown);
                    if (const auto s = c->shown.find(id); s != c->shown.end()) what = s->second;
                }
            }
            if (!id.empty()) problems::told(id, install, what);
        }
        if (r.runCommand) {
            uplink::Command command{r.commandId, "Bluetooth", r.heater, r.fan, at};
            {
                std::lock_guard<std::mutex> lock(mu);
                if (Client* c = find(serial)) command.from = "the " + c->session.client() + " over Bluetooth";
            }
            handleCommand(command, [to = serial, id = r.commandId](const uplink::CommandResult& res) {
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
        everyoneWants(Outbox::What::settings);
    }

    oweProblems();
    sendTestBackup();

    // The day series changed (each minute): every signed-in client gets it.
    static uint32_t daySent = UINT32_MAX;
    if (const uint32_t v = history::dayVersion(); v != daySent && v) {
        daySent = v;
        everyoneWants(Outbox::What::day);
    }

    // Snapshots every 5 s to each client that wants them.
    {
        std::lock_guard<std::mutex> lock(mu);
        const Millis now = nowMs();
        for (auto& c : clientList)
            if (c.session.live() && now - c.lastSnap >= kSnapEvery) {
                c.lastSnap = now;
                c.out.want(Outbox::What::snapshot);
            }
    }

    sendAll();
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
