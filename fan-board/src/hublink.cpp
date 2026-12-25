#include "hublink.h"

#include <Arduino.h>
#include <NimBLEDevice.h>

#include <atomic>
#include <mutex>

#include "broadcast.h"
#include "buttons.h"
#include "news.h"
#include "notes.h"
#include "secrets.h"
#include "session.h"

namespace hublink {

namespace {
constexpr uint32_t kEveryMs = 1000;
constexpr uint16_t kNobody = BLE_HS_CONN_HANDLE_NONE;

std::mutex mu;  // the session and the notes: Bluetooth's task and the main loop
board::Notes notes;
std::atomic<bool> asksUpdate{false};
board::Session session(fanlink::secretFrom(FAN_SECRET), buttons::press, buttons::set, [] { asksUpdate = true; });
uint16_t peer = kNobody;
NimBLECharacteristic* tell = nullptr;
fanlink::Report last;
uint32_t lastAt = 0;
uint32_t connects = 0, restarts = 0;  // connections taken; times the broadcast had stopped by itself

bool send(const fanlink::Tell& t) {
    const fanlink::Bytes b = fanlink::write(t);
    return tell->notify(b.d.data(), b.n);
}

/// What happened since the hub was last here, one at a time; one it can't be sent stays for the next round.
void tellNotes() {
    fanlink::Tell t;
    {
        std::lock_guard<std::mutex> lock(mu);
        t.note = notes.next(millis());
    }
    if (!t.note || !send(t)) return;
    std::lock_guard<std::mutex> lock(mu);
    notes.told();
}

struct Server : NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
        std::lock_guard<std::mutex> lock(mu);
        peer = info.getConnHandle();
        connects++;
        session.connected(millis());
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {  // and it broadcasts again by itself
        std::lock_guard<std::mutex> lock(mu);
        peer = kNobody;
        session.disconnected();
    }
} server;

struct Asked : NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* c, NimBLEConnInfo&) override {
        const NimBLEAttValue v = c->getValue();
        fanlink::Tell t;
        {
            std::lock_guard<std::mutex> lock(mu);
            t = session.received(v.data(), v.size());
        }
        send(t);
    }
} asked;

/// The new report on air, and in the copy the library restores after a failed connection (broadcast.h).
void air(const fanlink::Report& r) {
    broadcast::data = fanlink::broadcast(r);
    const ble_hs_adv_fields f = broadcast::fields();
    if (const int rc = ble_gap_adv_set_fields(&f)) Serial.printf("ble: broadcast not updated (%d)\n", rc);
}
}  // namespace

void note(fanlink::Note::What what, int32_t value) {
    Serial.printf("%s\n", fanlink::text({what, value}).c_str());
    std::lock_guard<std::mutex> lock(mu);
    notes.add(what, value, millis());
}

void begin(const fanlink::Report& first) {
    last = first;
    NimBLEDevice::init(fanlink::kName);
    NimBLEServer* s = NimBLEDevice::createServer();
    s->setCallbacks(&server, false);
    s->advertiseOnDisconnect(true);
    NimBLEService* service = s->createService(fanlink::kService);
    service->createCharacteristic(fanlink::kAsk, NIMBLE_PROPERTY::WRITE)->setCallbacks(&asked);
    tell = service->createCharacteristic(fanlink::kTell, NIMBLE_PROPERTY::NOTIFY);
    s->start();

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    NimBLEAdvertisementData ad, reply;
    broadcast::data = fanlink::broadcast(last);
    ad.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    ad.setManufacturerData(broadcast::data.data(), broadcast::data.size());
    reply.setName(fanlink::kName);
    reply.addServiceUUID(fanlink::kService);
    adv->setAdvertisementData(ad);
    adv->setScanResponseData(reply);
    adv->setMinInterval(320), adv->setMaxInterval(400);  // 200-250 ms
    if (!adv->start()) Serial.printf("ble: broadcasting failed to start\n");
}

void poll(const fanlink::Report& r) {
    uint16_t drop = kNobody;
    bool signedIn, alone;
    static uint16_t dropped = kNobody;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (session.hangUp(millis())) drop = peer;
        signedIn = session.signedIn();
        alone = peer == kNobody;
    }
    if (drop != kNobody) {
        NimBLEDevice::getServer()->disconnect(drop);
        if (drop != dropped) note(fanlink::Note::What::hungUp);  // once each: it can take a few rounds to go
    }
    dropped = drop;
    if (signedIn) tellNotes();

    if (!board::news(r, last) && millis() - lastAt < kEveryMs) return;
    lastAt = millis(), last = r;
    air(r);
    if (alone && !NimBLEDevice::getAdvertising()->isAdvertising() && NimBLEDevice::startAdvertising()) {
        restarts++;
        note(fanlink::Note::What::broadcastStopped);
    }
    if (signedIn) {
        fanlink::Tell t;
        t.report = r;
        send(t);
    }
}

bool updateAsked() { return asksUpdate.exchange(false); }

bool hubConnected() {
    std::lock_guard<std::mutex> lock(mu);
    return session.signedIn();
}

const char* status() {
    std::lock_guard<std::mutex> lock(mu);
    static char line[90];
    snprintf(line, sizeof line, "%s, %lu connections, broadcast restarted %lu times",
             peer == kNobody      ? "broadcasting"
             : session.signedIn() ? "hub connected"
                                  : "someone connecting",
             (unsigned long)connects, (unsigned long)restarts);
    return line;
}

}  // namespace hublink
