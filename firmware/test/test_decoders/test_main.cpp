// Decoder tests against JunoKit's shared vectors (JunoKit/Tests/JunoKitTests/Fixtures/vectors.json).
// The Swift side checks the same file in VectorsTests.swift.
#include <ArduinoJson.h>
#include <unity.h>

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "bthome.h"
#include "mopeka.h"
#include "redodo.h"
#include "starlink.h"
#include "velit.h"
#include "victron.h"

using namespace juno;

static JsonDocument doc;

static std::vector<uint8_t> hex(const char* s) {
    std::vector<uint8_t> out;
    for (size_t i = 0; s[i] && s[i + 1]; i += 2) out.push_back(uint8_t(std::stoul(std::string(s + i, 2), nullptr, 16)));
    return out;
}

#define NEAR(tol, expected, actual) TEST_ASSERT_DOUBLE_WITHIN(tol, expected, actual)

void setUp() {}
void tearDown() {}

void test_redodo() {
    for (JsonObject c : doc["redodo"].as<JsonArray>()) {
        auto f = hex(c["frame"]);
        // Split delivery through the assembler, like BLE notifications.
        redodo::FrameAssembler a;
        std::vector<uint8_t> frame;
        TEST_ASSERT_FALSE(a.append(f.data(), 20, frame));
        TEST_ASSERT_TRUE(a.append(f.data() + 20, f.size() - 20, frame));
        auto r = redodo::parse(frame);
        TEST_ASSERT_TRUE(r.has_value());
        NEAR(0.0001, c["volts"].as<double>(), r->volts);
        NEAR(0.0001, c["amps"].as<double>(), r->amps);
        TEST_ASSERT_EQUAL(c["soc"].as<int>(), r->socPercent);
        NEAR(0.001, c["remainingAh"].as<double>(), r->remainingAh);
        TEST_ASSERT_EQUAL(c["capacityAh"].as<int>(), r->capacityAh);
        JsonArray cells = c["cells"];
        TEST_ASSERT_EQUAL(cells.size(), r->cellMillivolts.size());
        for (size_t i = 0; i < cells.size(); i++) TEST_ASSERT_EQUAL(cells[i].as<int>(), r->cellMillivolts[i]);
        TEST_ASSERT_EQUAL(c["cellTempC"].as<int>(), r->cellTempC);
        TEST_ASSERT_EQUAL(c["cycles"].as<int>(), r->cycles);

        // A corrupted checksum is rejected.
        f.back() ^= 0xFF;
        redodo::FrameAssembler b;
        TEST_ASSERT_FALSE(b.append(f.data(), f.size(), frame));
    }
}

void test_velit_frames() {
    for (JsonObject c : doc["velitFrames"].as<JsonArray>()) {
        auto got = velit::frame(velit::Function(c["fn"].as<int>()), hex(c["data"]));
        auto want = hex(c["hex"]);
        TEST_ASSERT_EQUAL_MESSAGE(want.size(), got.size(), c["name"].as<const char*>());
        TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(want.data(), got.data(), want.size(), c["name"].as<const char*>());
    }
    // The named builders match the frames too.
    TEST_ASSERT_TRUE(velit::turnOn(true) == hex("550C000000010000002D01020092"));
    TEST_ASSERT_TRUE(velit::turnOff() == hex("550C000000010000002D02000091"));
    TEST_ASSERT_TRUE(velit::setTemp(70) == hex("550C000000010000002D084600DD"));
}

// Altitude is signed: below sea level comes as e.g. 0xFFCF (-49); 0xFFFF is "no reading".
void test_velit_altitude_is_signed() {
    auto payload = [](uint8_t hi, uint8_t lo) {
        std::vector<uint8_t> p(13, 0xFF);
        p[0] = 0;  // fault
        p[1] = 0x00, p[2] = 0x84;  // 13.2 V
        p[11] = hi, p[12] = lo;
        return p;
    };
    TEST_ASSERT_EQUAL(-49, *velit::parseSensors(payload(0xFF, 0xCF), true)->altitude);
    TEST_ASSERT_EQUAL(246, *velit::parseSensors(payload(0x00, 0xF6), true)->altitude);
    TEST_ASSERT_FALSE(velit::parseSensors(payload(0xFF, 0xFF), true)->altitude.has_value());
}

void test_velit_replies() {
    for (JsonObject c : doc["velitStatus"].as<JsonArray>()) {
        auto b = hex(c["hex"]);
        auto u = velit::unwrap(b.data(), b.size());
        TEST_ASSERT_TRUE(u.has_value());
        TEST_ASSERT_EQUAL(c["function"].as<int>(), u->function);
        auto s = velit::parseStatus(u->payload);
        TEST_ASSERT_TRUE(s.has_value());
        TEST_ASSERT_EQUAL(c["fault"].as<int>(), s->fault);
        TEST_ASSERT_EQUAL(c["thermostat"].as<bool>(), s->thermostatMode);
        TEST_ASSERT_EQUAL(c["gear"].as<int>(), s->gear);
        TEST_ASSERT_EQUAL(c["setTemp"].as<int>(), s->setTemp);
        TEST_ASSERT_EQUAL(c["fahrenheit"].as<bool>(), s->fahrenheit);
        TEST_ASSERT_EQUAL(c["state"].as<int>(), s->machineState);
    }
    for (JsonObject c : doc["velitSensors"].as<JsonArray>()) {
        auto b = hex(c["hex"]);
        auto u = velit::unwrap(b.data(), b.size());
        TEST_ASSERT_TRUE(u.has_value());
        TEST_ASSERT_EQUAL(c["function"].as<int>(), u->function);
        auto s = velit::parseSensors(u->payload, c["fahrenheit"].as<bool>());
        TEST_ASSERT_TRUE(s.has_value());
        TEST_ASSERT_EQUAL(c["roomTemp"].as<int>(), *s->roomTemp);
        NEAR(0.001, c["supplyVolts"].as<double>(), *s->supplyVolts);
        TEST_ASSERT_EQUAL(c["altitude"].as<int>(), *s->altitude);
    }
}

void test_victron() {
    for (JsonObject c : doc["victron"].as<JsonArray>()) {
        auto key = hex(c["key"]);
        uint16_t iv = c["iv"].as<uint16_t>();
        auto plain = hex(c["plain"]);
        std::vector<uint8_t> ct(plain.size());
        TEST_ASSERT_TRUE(victron::aesCtr(plain.data(), plain.size(), ct.data(), key.data(), iv));
        std::vector<uint8_t> payload = {0x10, 0x02, 0x56, 0xA0, 0x01, uint8_t(iv & 0xFF), uint8_t(iv >> 8), key[0]};
        payload.insert(payload.end(), ct.begin(), ct.end());

        auto r = victron::decode(payload.data(), payload.size(), key.data());
        TEST_ASSERT_TRUE(r.error == victron::Error::none);
        TEST_ASSERT_EQUAL(c["model"].as<int>(), r.model);
        TEST_ASSERT_EQUAL(c["chargeState"].as<int>(), *r.solar.chargeState);
        NEAR(0.001, c["volts"].as<double>(), *r.solar.volts);
        NEAR(0.001, c["amps"].as<double>(), *r.solar.amps);
        TEST_ASSERT_EQUAL(c["yieldWh"].as<int>(), *r.solar.yieldWh);
        TEST_ASSERT_EQUAL(c["pvW"].as<int>(), *r.solar.pvW);
        TEST_ASSERT_TRUE(c["loadAmps"].isNull() && !r.solar.loadAmps.has_value());

        auto wrong = key;
        wrong[0] ^= 0xFF;
        TEST_ASSERT_TRUE(victron::decode(payload.data(), payload.size(), wrong.data()).error ==
                         victron::Error::keyMismatch);
    }
}

void test_bthome() {
    for (JsonObject c : doc["bthome"].as<JsonArray>()) {
        auto b = hex(c["hex"]);
        auto r = bthome::decode(b.data(), b.size());
        TEST_ASSERT_TRUE(r.error == bthome::Error::none);
        if (!c["battery"].isNull()) TEST_ASSERT_EQUAL(c["battery"].as<int>(), *r.reading.batteryPercent);
        if (!c["humidity"].isNull()) NEAR(0.001, c["humidity"].as<double>(), *r.reading.humidityPercent);
        if (!c["packetID"].isNull()) TEST_ASSERT_EQUAL(c["packetID"].as<int>(), *r.reading.packetID);
        NEAR(0.001, c["tempC"].as<double>(), *r.reading.temperatureC);
        TEST_ASSERT_EQUAL(c["button"].as<bool>(), r.reading.buttonPressed);
    }
    for (JsonObject c : doc["bthomeErrors"].as<JsonArray>()) {
        auto b = hex(c["hex"]);
        auto e = bthome::decode(b.data(), b.size()).error;
        std::string want = c["error"].as<std::string>();
        TEST_ASSERT_TRUE(want == "encrypted" ? e == bthome::Error::encrypted : e == bthome::Error::unsupportedVersion);
    }
}

void test_mopeka() {
    for (JsonObject c : doc["mopeka"].as<JsonArray>()) {
        auto p = hex(c["payload"]);
        auto r = mopeka::decode(p.data(), p.size());
        TEST_ASSERT_TRUE(r.has_value());
        TEST_ASSERT_EQUAL(c["sensorType"].as<int>(), r->sensorType);
        TEST_ASSERT_EQUAL(c["quality"].as<int>(), r->quality);
        NEAR(c["levelTol"].as<double>(), c["levelMM"].as<double>(), r->levelMM);
        TEST_ASSERT_EQUAL_STRING(c["sensorID"].as<const char*>(), r->sensorID);
        if (!c["batteryVolts"].isNull()) NEAR(0.001, c["batteryVolts"].as<double>(), r->batteryVolts);
        if (!c["temperatureC"].isNull()) TEST_ASSERT_EQUAL(c["temperatureC"].as<int>(), r->temperatureC);
        if (!c["sync"].isNull()) TEST_ASSERT_EQUAL(c["sync"].as<bool>(), r->syncPressed);
        if (!c["tiltX"].isNull()) NEAR(0.0001, c["tiltX"].as<double>() / 1024, r->tiltX);
        if (!c["tiltY"].isNull()) NEAR(0.0001, c["tiltY"].as<double>() / 1024, r->tiltY);
    }
    for (JsonVariant v : doc["mopekaRejects"].as<JsonArray>()) {
        auto p = hex(v.as<const char*>());
        TEST_ASSERT_FALSE(mopeka::decode(p.data(), p.size()).has_value());
    }
}

static std::vector<uint8_t> fixture(const std::string& name) {
    std::string path = VECTORS_PATH;
    path = path.substr(0, path.rfind('/') + 1) + name;
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

void test_starlink() {
    JsonObject c = doc["starlink"];
    auto sb = fixture(c["statusFile"]);
    auto hb = fixture(c["historyFile"]);
    TEST_ASSERT_TRUE(sb.size() > 0 && hb.size() > 0);
    starlink::Status s;
    starlink::History h;
    std::string err;
    TEST_ASSERT_TRUE_MESSAGE(starlink::decodeStatus(sb.data(), sb.size(), s, &err), err.c_str());
    TEST_ASSERT_TRUE_MESSAGE(starlink::decodeHistory(hb.data(), hb.size(), h, &err), err.c_str());
    auto sum = starlink::summary(s, &h);
    printf("starlink: uptime %.0f  timeObstructed %.7f  latency %.3f  power %zu  latencyN %zu  outages %zu\n",
           s.uptimeS, s.timeObstructed.value_or(-1), s.latencyMs.value_or(-1), h.powerW.size(),
           h.latencyMs.size(), h.outages.size());
    printf("summary: %s  latency %.4f  up %.6f  loss %.6f  powerNow %.4f avg %.4f min %.4f max %.4f\n",
           starlink::stateName(sum.state), sum.latencyMs.value_or(-1), sum.upFraction.value_or(-1),
           sum.packetLoss.value_or(-1), sum.powerNowW.value_or(-1), sum.powerAvgW.value_or(-1),
           sum.powerMinW.value_or(-1), sum.powerMaxW.value_or(-1));
    for (auto& d : sum.dropouts) printf("  dropout %s %d %.4f\n", d.cause.c_str(), d.count, d.seconds);

    JsonObject e = c["expect"];
    if (e.isNull()) return;
    NEAR(0.5, e["uptimeS"].as<double>(), s.uptimeS);
    NEAR(1e-6, e["timeObstructed"].as<double>(), *s.timeObstructed);
    TEST_ASSERT_EQUAL(e["mapValid"].as<bool>(), s.obstructionMapValid);
    TEST_ASSERT_EQUAL(e["disablementCode"].as<int>(), *s.disablementCode);
    TEST_ASSERT_EQUAL(e["alerts"].as<JsonArray>().size(), s.alerts.size());
    TEST_ASSERT_EQUAL(e["powerSamples"].as<int>(), int(h.powerW.size()));
    TEST_ASSERT_EQUAL(e["outages"].as<int>(), int(h.outages.size()));
    TEST_ASSERT_EQUAL_STRING(e["state"].as<const char*>(), starlink::stateName(sum.state));
    NEAR(1e-3, e["latencyMs"].as<double>(), *sum.latencyMs);
    NEAR(1e-5, e["upFraction"].as<double>(), *sum.upFraction);
    NEAR(1e-5, e["packetLoss"].as<double>(), *sum.packetLoss);
    NEAR(1e-3, e["powerNowW"].as<double>(), *sum.powerNowW);
    NEAR(1e-3, e["powerAvgW"].as<double>(), *sum.powerAvgW);
    JsonArray drops = e["dropouts"];
    TEST_ASSERT_EQUAL(drops.size(), sum.dropouts.size());
    for (size_t i = 0; i < drops.size(); i++) {
        TEST_ASSERT_EQUAL_STRING(drops[i]["cause"].as<const char*>(), sum.dropouts[i].cause.c_str());
        TEST_ASSERT_EQUAL(drops[i]["count"].as<int>(), sum.dropouts[i].count);
        NEAR(1e-3, drops[i]["seconds"].as<double>(), sum.dropouts[i].seconds);
    }
}

void test_starlink_ring_order() {
    // 4-slot ring, 6 samples written: slots hold [5, 6, 3, 4] → oldest first is 3, 4, 5, 6.
    auto a = starlink::ordered({5, 6, 3, 4}, 6);
    TEST_ASSERT_TRUE((a == std::vector<double>{3, 4, 5, 6}));
    auto b = starlink::ordered({1, 2, 0, 0}, 2);
    TEST_ASSERT_TRUE((b == std::vector<double>{1, 2}));
}

int main() {
    std::ifstream in(VECTORS_PATH);
    std::stringstream ss;
    ss << in.rdbuf();
    if (deserializeJson(doc, ss.str())) {
        printf("Could not read %s\n", VECTORS_PATH);
        return 1;
    }
    UNITY_BEGIN();
    RUN_TEST(test_redodo);
    RUN_TEST(test_velit_frames);
    RUN_TEST(test_velit_replies);
    RUN_TEST(test_velit_altitude_is_signed);
    RUN_TEST(test_victron);
    RUN_TEST(test_bthome);
    RUN_TEST(test_mopeka);
    RUN_TEST(test_starlink);
    RUN_TEST(test_starlink_ring_order);
    return UNITY_END();
}
