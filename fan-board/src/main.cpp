// The roof fan's board (VanTurtle Smart Controller, ESP32-C3): docs/HUB.md, "Roof fan". It presses
// the fan's buttons (buttons.h) when the hub asks over Bluetooth (hublink.h), and reports what it measures.
// The van Wi-Fi comes on only for firmware updates, when asked (window.h).
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>

#include "buttons.h"
#include "hublink.h"
#include "peak.h"
#include "prove.h"
#include "secrets.h"
#include "window.h"

// Arduino marks a new firmware good at boot unless this returns true; Prove decides instead.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
using What = fanlink::Note::What;
constexpr const char* kName = "junofan";  // junofan.local

// VanTurtle's custom firmware specification.
constexpr uint8_t kRed = buttons::kLight, kGreen = 8;  // low lights them; both must be high as the chip starts
constexpr uint8_t kAutoLight = 7;                      // low: the fan is in Auto
constexpr uint8_t kSda = 18, kScl = 19;
constexpr uint8_t kSensor = 0x44;  // INA226 power sensor (undocumented; found 2026-12-23)
constexpr uint32_t kRetryMs = 30'000, kWatchdogMs = 30'000;

std::unique_ptr<board::Prove> prove;
WiFiServer console(23);
board::Window window;
bool radio = false, online = false;  // Wi-Fi switched on; joined, ready for updates
uint32_t triedAt = 0;
bool missed = false;  // the van network, since the Wi-Fi was switched on

fanlink::Restart restart() {
    using fanlink::Restart;
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return Restart::powerOn;
        case ESP_RST_SW: return Restart::software;
        case ESP_RST_PANIC: return Restart::crash;
        case ESP_RST_BROWNOUT: return Restart::brownout;
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return Restart::watchdog;
        default: return Restart::other;
    }
}

/// A 16-bit register of the power sensor; false if it doesn't answer.
bool sensor(uint8_t reg, uint16_t& out) {
    Wire.beginTransmission(kSensor);
    Wire.write(reg);
    if (Wire.endTransmission() != 0 || Wire.requestFrom(kSensor, uint8_t(2)) != 2) return false;
    out = uint16_t(Wire.read()) << 8;
    out |= uint8_t(Wire.read());
    return true;
}

/// Averages 128 readings, every 0.28 s: the fan's motor draws in pulses, and single readings missed by a watt.
/// (INA226 configuration: its default, 0x4127, with averaging.) It forgets this when it loses power.
void averageSensor() {
    constexpr uint16_t kConfig = 0x4927;
    uint16_t now = 0;
    if (!sensor(0, now) || now == kConfig) return;
    Wire.beginTransmission(kSensor);
    Wire.write(uint8_t(0)), Wire.write(uint8_t(kConfig >> 8)), Wire.write(uint8_t(kConfig));
    Wire.endTransmission();
}

/// What the hub is told.
fanlink::Report measured() {
    static fanlink::Report r;
    static uint32_t readAt = 0;
    if (!r.boot) r.boot = esp_random() | 1, r.powerCut = esp_reset_reason() == ESP_RST_POWERON;
    static board::Peak peak;
    static bool sensorOk = true;  // so a board that starts without it says so
    if (!readAt || millis() - readAt >= 300) {
        readAt = millis() | 1;
        averageSensor();
        uint16_t shunt = 0, bus = 0;
        const bool heard = sensor(1, shunt) && sensor(2, bus);
        if (heard != sensorOk) hublink::note(heard ? What::sensorBack : What::sensorLost);
        r.sensor = sensorOk = heard;
        r.shunt = int16_t(shunt), r.millivolts = uint16_t(bus * 5 / 4);  // 1.25 mV each
        if (r.sensor) peak.add(r.shunt, millis());
        r.peak = r.sensor ? fanlink::peakStep(peak.highest()) : 0;
    }
    r.lastPress = buttons::lastDone();
    r.autoLight = !digitalRead(kAutoLight);
    r.wifi = online, r.trial = prove->pending();
    return r;
}

void report(Print& to) {
    uint16_t maker = 0, die = 0, shunt = 0, bus = 0;
    const bool heard = sensor(0xFE, maker) && sensor(0xFF, die) && sensor(1, shunt) && sensor(2, bus);
    to.printf("junofan built %s %s, slot %s, up %lu s; %s\n", __DATE__, __TIME__,
              esp_ota_get_running_partition()->label, millis() / 1000,
              fanlink::text({What::started, int32_t(restart())}).c_str());
    if (heard)
        to.printf("power sensor: maker %04X, die %04X, %.2f V, shunt %.1f uV\n", maker, die, bus * 0.00125,
                  int16_t(shunt) * 2.5);
    else to.printf("power sensor: no answer\n");
    to.printf("bluetooth: %s, last press %lu\n", hublink::status(), (unsigned long)buttons::lastDone());
    to.printf("auto light: %s, CALIBRATE: %s, wifi: %s %d dBm, heap %lu KB\n", digitalRead(kAutoLight) ? "off" : "on",
              digitalRead(9) ? "up" : "pressed", online ? WiFi.localIP().toString().c_str() : "not joined",
              online ? WiFi.RSSI() : 0, (unsigned long)(ESP.getFreeHeap() / 1024));
}

/// iPhones type a curly apostrophe where a straight one is expected; treat them as equal (as the hub does).
String plain(String s) {
    s.replace("\xE2\x80\x99", "'");
    s.replace("\xE2\x80\x98", "'");
    return s;
}

/// Looks for the van network, by name or by its router, and joins it.
void join() {
    triedAt = millis();
    WiFi.disconnect();
    const int n = WiFi.scanNetworks(false, false, false, 120);
    for (int i = 0; i < n; i++) {
        if (plain(WiFi.SSID(i)) != plain(WIFI_SSID) && !WiFi.BSSIDstr(i).equalsIgnoreCase(WIFI_ROUTER_MAC)) continue;
        Serial.printf("wifi: found the van network, %d dBm, joining\n", WiFi.RSSI(i));
        WiFi.begin(WiFi.SSID(i).c_str(), WIFI_PASSWORD, WiFi.channel(i), WiFi.BSSID(i));
        WiFi.scanDelete();
        return;
    }
    if (!missed) hublink::note(What::noWifi, n);  // once each time it's switched on
    missed = true;
    WiFi.scanDelete();
}

/// `on`: an update may come (window.h).
void wifi(bool on) {
    if (on && !radio) {
        radio = true, missed = false;
        WiFi.mode(WIFI_STA);
        join();
    }
    const bool up = on && radio && WiFi.status() == WL_CONNECTED;
    if (up && !online) {
        online = true;
        if (MDNS.begin(kName)) MDNS.enableArduino(3232, true);
        ArduinoOTA.begin();
        console.begin();
        Serial.printf("wifi: joined, ready for updates\n");
        report(Serial);
    } else if (!up && online) {
        online = false;
        ArduinoOTA.end();
        console.end();
        MDNS.end();
        Serial.printf(on ? "wifi: lost\n" : "wifi: update time is over\n");
    }
    if (!on && radio) {
        radio = false;
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        Serial.printf("wifi: off\n");
    }
    if (on && !up && millis() - triedAt >= kRetryMs) join();
}
/// Serial commands, for the bench: over Wi-Fi the board only says how it is.
void command(const String& line) {
    unsigned tap, power, hold, gap;
    if (line == "report") report(Serial);
    else if (line == "update") window.ask(millis()), Serial.printf("wifi on for ten minutes\n");
    else if (line == "test") buttons::selfTest(Serial);
    else if (line == "freeze") buttons::freezeTest(Serial, false);
    else if (line == "freeze hard") buttons::freezeTest(Serial, true);
    else if (sscanf(line.c_str(), "timing %u %u %u %u", &tap, &power, &hold, &gap) == 4)
        buttons::set({uint16_t(tap), uint16_t(power), uint16_t(hold), uint16_t(gap)}), Serial.printf("timing set\n");
    else if (line.startsWith("press ")) Serial.printf("%s\n", buttons::pressNamed(line.substring(6).c_str()));
    else if (line.length())
        Serial.printf(
            "report | update | test | press <power|faster|slower|direction|auto|hold|lid> | "
            "timing <tap> <power> <hold> <gap> | freeze [hard]\n");
}
}  // namespace

void setup() {
    // First of all: no button held. A held one blocks the fan's own keypad and remote.
    buttons::begin();
    for (uint8_t pin : {kRed, kGreen}) digitalWrite(pin, HIGH), pinMode(pin, OUTPUT), digitalWrite(pin, HIGH);
    pinMode(kAutoLight, INPUT_PULLUP);
    pinMode(9, INPUT_PULLUP);

    esp_task_wdt_config_t dog = {.timeout_ms = kWatchdogMs, .idle_core_mask = 0, .trigger_panic = true};
    if (esp_task_wdt_reconfigure(&dog) != ESP_OK) esp_task_wdt_init(&dog);
    esp_task_wdt_add(nullptr);

    Serial.begin(115200);
    Wire.begin(kSda, kScl);

    esp_ota_img_states_t state;
    const bool pending = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                         state == ESP_OTA_IMG_PENDING_VERIFY;
    prove = std::make_unique<board::Prove>(pending);
    Serial.printf("\n%s\n", pending ? "firmware: new, on trial" : "firmware: established");
    report(Serial);

    ArduinoOTA.setHostname(kName);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.setMdnsEnabled(false);  // wifi() announces it
    ArduinoOTA.onProgress([](unsigned, unsigned) {
        esp_task_wdt_reset();  // an update takes longer than the watchdog allows
        digitalWrite(kRed, millis() / 100 % 2);
    });
    ArduinoOTA.onError([](ota_error_t e) {
        hublink::note(What::updateFailed, int32_t(e));
        digitalWrite(kRed, HIGH);
    });

    hublink::note(What::started, int32_t(restart()));
    hublink::begin(measured());

    WiFi.persistent(false);
    WiFi.setHostname(kName);
}

void loop() {
    esp_task_wdt_reset();
    hublink::poll(measured());
    const bool asked = hublink::updateAsked();
    if (asked) window.ask(millis()), Serial.printf("update asked for\n");
    wifi(window.on(millis(), prove->pending()));
    digitalWrite(kGreen, hublink::hubConnected() ? LOW : HIGH);
    if (online) {
        ArduinoOTA.handle();
        if (WiFiClient c = console.accept()) report(c), c.stop();
    }
    switch (prove->update(millis(), online, asked)) {
        case board::Verdict::good:
            esp_ota_mark_app_valid_cancel_rollback();
            hublink::note(What::provedGood);
            break;
        case board::Verdict::rollBack:
            Serial.printf("firmware: couldn't be updated again, going back to the last one\n");
            Serial.flush();
            esp_ota_mark_app_invalid_rollback_and_reboot();
            break;
        case board::Verdict::wait: break;
    }
    static uint32_t saidAt = 0;
    if (millis() - saidAt >= 10'000) saidAt = millis(), report(Serial);
    static String line;
    while (Serial.available()) {
        const char c = char(Serial.read());
        if (c != '\n' && c != '\r') line += c;
        else command(line), line = "";
    }
    delay(5);
}
