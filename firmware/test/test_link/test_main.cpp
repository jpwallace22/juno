// The hub's Bluetooth link to Juno: framing, the glance summary, and the per-client session rules.
#include <unity.h>

#include <string>

#include "command_id.h"
#include "framing.h"
#include "glance.h"
#include "link_session.h"

using namespace hub;

void setUp() {}
void tearDown() {}

static std::string message(size_t n) {
    std::string s;
    for (size_t i = 0; i < n; i++) s += char('a' + i % 26);
    return s;
}

void test_command_ids_in_the_log() {
    TEST_ASSERT_EQUAL_STRING("3fa9c1d2", shortId("3FA9C1D2-0E1D-4586-9787-30944A426A07").c_str());
    TEST_ASSERT_EQUAL_STRING("f9", shortId("f9").c_str());
    TEST_ASSERT_EQUAL_STRING("no-id", shortId("").c_str());
    TEST_ASSERT_EQUAL_STRING("1a2b0007", madeId("1a2b3c4d5e6f7081", 7).c_str());
    TEST_ASSERT_EQUAL_STRING("1a2b0000", madeId("1a2b3c4d5e6f7081", 0x10000).c_str());
    TEST_ASSERT_EQUAL_STRING("1a2bffff", shortId(madeId("1a2b3c4d5e6f7081", 0xFFFF)).c_str());  // already short
}

// ---- Framing

void test_split_and_join_at_common_mtus() {
    // iOS negotiates 185 (older) to 517; 23 is the BLE minimum. A snapshot is ~700 bytes.
    for (size_t mtu : {23u, 185u, 517u}) {
        for (size_t len : {0u, 1u, 699u, 700u, 4000u}) {
            const std::string m = message(len);
            const auto chunks = framing::split(7, m, mtu - 3);
            TEST_ASSERT_FALSE(chunks.empty());
            framing::Reassembler r;
            std::string out;
            for (size_t i = 0; i < chunks.size(); i++) {
                TEST_ASSERT_TRUE(chunks[i].size() <= mtu - 3);
                TEST_ASSERT_EQUAL(7, chunks[i][0]);
                TEST_ASSERT_EQUAL(i, chunks[i][1]);
                TEST_ASSERT_EQUAL(chunks.size(), chunks[i][2]);
                const auto res = r.add(chunks[i].data(), chunks[i].size(), out);
                TEST_ASSERT_TRUE(res == (i + 1 == chunks.size() ? framing::Reassembler::Result::done
                                                                : framing::Reassembler::Result::incomplete));
            }
            TEST_ASSERT_EQUAL_STRING(m.c_str(), out.c_str());
        }
    }
}

void test_split_refuses_what_cannot_fit() {
    TEST_ASSERT_TRUE(framing::split(0, message(300), 3).empty());            // no room for payload
    TEST_ASSERT_TRUE(framing::split(0, message(17 * 255 + 1), 20).empty());  // > 255 chunks
    TEST_ASSERT_FALSE(framing::split(0, message(17 * 255), 20).empty());     // exactly 255
    TEST_ASSERT_TRUE(framing::split(0, message(framing::kMaxMessage + 1), 514).empty());
}

void test_new_message_drops_an_incomplete_one() {
    const auto a = framing::split(1, message(100), 40);
    const auto b = framing::split(2, "{\"t\":\"live\",\"on\":true}", 40);
    framing::Reassembler r;
    std::string out;
    TEST_ASSERT_TRUE(r.add(a[0].data(), a[0].size(), out) == framing::Reassembler::Result::incomplete);
    for (size_t i = 0; i < b.size(); i++) r.add(b[i].data(), b[i].size(), out);
    TEST_ASSERT_EQUAL_STRING("{\"t\":\"live\",\"on\":true}", out.c_str());
    // The rest of the dropped message is refused, not glued on.
    TEST_ASSERT_TRUE(r.add(a[1].data(), a[1].size(), out) == framing::Reassembler::Result::dropped);
}

void test_out_of_order_or_malformed_chunks_are_dropped() {
    const auto a = framing::split(3, message(100), 40);
    framing::Reassembler r;
    std::string out;
    r.add(a[0].data(), a[0].size(), out);
    TEST_ASSERT_TRUE(r.add(a[2].data(), a[2].size(), out) == framing::Reassembler::Result::dropped);
    const uint8_t shortChunk[2] = {0, 0};
    TEST_ASSERT_TRUE(r.add(shortChunk, 2, out) == framing::Reassembler::Result::dropped);
    const uint8_t badIndex[4] = {0, 3, 2, 'x'};  // index 3 of 2
    TEST_ASSERT_TRUE(r.add(badIndex, 4, out) == framing::Reassembler::Result::dropped);
    // And it recovers for the next good message.
    for (const auto& c : a) r.add(c.data(), c.size(), out);
    TEST_ASSERT_EQUAL_STRING(message(100).c_str(), out.c_str());
}

void test_message_number_wraps() {
    const auto c = framing::split(255, "x", 20);
    TEST_ASSERT_EQUAL(255, c[0][0]);
}

// ---- Glance

static uint16_t u16(const std::array<uint8_t, kGlanceSize>& b, size_t at) { return b[at] | b[at + 1] << 8; }

void test_glance_layout() {
    const Millis now = 100 * kSecond;
    VanState v;
    juno::redodo::Reading bat;
    bat.socPercent = 78;
    bat.volts = 13.29;
    bat.amps = -2.1;
    v.battery = bat, v.batteryAt = now - 12 * kSecond;
    juno::velit::Status h;
    h.machineState = 1, h.thermostatMode = true, h.fahrenheit = true, h.setTemp = 68;
    v.heater = h, v.heaterAt = now;
    juno::velit::Sensors hs;
    hs.roomTemp = -5;
    v.heaterSensors = hs;
    juno::bthome::Reading f;
    f.temperatureC = 3.5;  // 38.3 °F
    v.fridge = f, v.fridgeAt = now;
    v.propaneTrustedMM = 165.2, v.propaneTrustedAt = now;  // 60 %
    juno::victron::Solar s;
    s.pvW = 240;
    v.solar = s, v.solarAt = now;

    const auto b = encodeGlance(v, now, 1'765'000'000u, {true, true});
    TEST_ASSERT_EQUAL(1, b[0]);
    TEST_ASSERT_EQUAL_UINT32(1'765'000'000u, b[1] | b[2] << 8 | b[3] << 16 | uint32_t(b[4]) << 24);
    TEST_ASSERT_EQUAL(78, b[5]);
    TEST_ASSERT_EQUAL(1329, u16(b, 6));
    TEST_ASSERT_EQUAL(-21, int16_t(u16(b, 8)));
    TEST_ASSERT_EQUAL(12, u16(b, 10));
    TEST_ASSERT_EQUAL(1, b[12]);
    TEST_ASSERT_EQUAL(0b111, b[13]);  // on, thermostat, °F
    TEST_ASSERT_EQUAL(68, b[14]);
    TEST_ASSERT_EQUAL(-5, int8_t(b[15]));
    TEST_ASSERT_EQUAL(383, int16_t(u16(b, 18)));
    TEST_ASSERT_EQUAL(60, b[22]);
    TEST_ASSERT_EQUAL(240, u16(b, 25));
    TEST_ASSERT_EQUAL(1, b[29]);  // battery good
    v.battery->socPercent = 35;
    TEST_ASSERT_EQUAL(2, encodeGlance(v, now, 0, {})[29]);  // low
    v.battery->socPercent = 12;
    TEST_ASSERT_EQUAL(3, encodeGlance(v, now, 0, {})[29]);  // critical
    TEST_ASSERT_EQUAL(0b11, b[30]);
    v.heaterSensors.reset();  // it answered, but not with its sensors
    TEST_ASSERT_EQUAL(-128, int8_t(encodeGlance(v, now, 0, {})[15]));
}

void test_glance_fan() {
    const Millis now = 100 * kSecond;
    VanState v;
    TEST_ASSERT_EQUAL(0xFFFF, u16(encodeGlance(v, now, 0, {}), 32));  // its board never heard
    fan::View f;
    f.known = true;
    const auto flags = [&](fan::Mode m, bool busy) {
        f.mode = m, f.busy = busy;
        v.fan = f, v.fanAt = now - 3 * kSecond;
        return int(encodeGlance(v, now, 0, {})[31]);
    };
    TEST_ASSERT_EQUAL(0, flags(fan::Mode::off, false));
    TEST_ASSERT_EQUAL(0b10, flags(fan::Mode::off, true));  // turning off
    TEST_ASSERT_EQUAL(1, flags(fan::Mode::vent, false));   // stopped, its lid open
    TEST_ASSERT_EQUAL(1, flags(fan::Mode::automatic, false));
    TEST_ASSERT_EQUAL(0b11, flags(fan::Mode::manual, true));
    TEST_ASSERT_EQUAL(3, u16(encodeGlance(v, now, 0, {}), 32));
}

void test_glance_unknowns() {
    const auto b = encodeGlance(VanState{}, 10 * kSecond, 0, {});
    for (size_t at : {10u, 16u, 20u, 23u, 27u}) TEST_ASSERT_EQUAL_HEX16(0xFFFF, u16(b, at));
    TEST_ASSERT_EQUAL(0, b[5]);
    TEST_ASSERT_EQUAL(0, b[29]);
    TEST_ASSERT_EQUAL(0, b[30]);
}

// ---- Session

void test_cmd_before_hello_is_refused() {
    LinkSession s("secret", std::nullopt);
    const auto r = s.onMessage(R"({"t":"cmd","id":"c1","heater":{"on":true}})");
    TEST_ASSERT_FALSE(r.runCommand);
    TEST_ASSERT_EQUAL_STRING(R"({"t":"ack","id":"c1","ok":false,"why":"not-authorized"})", r.immediate.c_str());
    TEST_ASSERT_FALSE(s.authed());
}

void test_wrong_token_is_ignored() {
    LinkSession s("secret", std::nullopt);
    TEST_ASSERT_FALSE(s.onMessage(R"({"t":"hello","token":"guess","client":"phone"})").welcome);
    TEST_ASSERT_FALSE(s.onMessage(R"({"t":"hello","client":"phone"})").welcome);
    TEST_ASSERT_FALSE(s.authed());
    TEST_ASSERT_FALSE(LinkSession("", std::nullopt)
                          .onMessage(R"({"t":"hello","token":""})")
                          .welcome);  // no token set: nobody gets in
}

void test_hello_then_live_and_commands() {
    LinkSession s("secret", std::nullopt);
    TEST_ASSERT_TRUE(s.onMessage(R"({"t":"hello","token":"secret","client":"watch","app":"1.0"})").welcome);
    TEST_ASSERT_TRUE(s.live());
    TEST_ASSERT_EQUAL_STRING("watch", s.client().c_str());
    s.onMessage(R"({"t":"live","on":false})");
    TEST_ASSERT_TRUE(s.authed());
    TEST_ASSERT_FALSE(s.live());
    const auto r = s.onMessage(R"({"t":"cmd","id":"c2","heater":{"temp":70}})");
    TEST_ASSERT_TRUE(r.runCommand);
    TEST_ASSERT_EQUAL_STRING("c2", r.commandId.c_str());
    TEST_ASSERT_EQUAL_STRING(R"({"temp":70})", r.heater.c_str());
}

void test_fan_commands_too() {
    LinkSession s("secret", std::nullopt);
    TEST_ASSERT_FALSE(s.onMessage(R"({"t":"cmd","id":"f0","fan":{"resync":true}})").runCommand);  // not before hello
    s.onMessage(R"({"t":"hello","token":"secret"})");
    auto r = s.onMessage(R"({"t":"cmd","id":"f1","fan":{"mode":"manual","speed":6}})");
    TEST_ASSERT_TRUE(r.runCommand);
    TEST_ASSERT_EQUAL_STRING("f1", r.commandId.c_str());
    TEST_ASSERT_EQUAL_STRING(R"({"mode":"manual","speed":6})", r.fan.c_str());
    TEST_ASSERT_TRUE(r.heater.empty());
    r = s.onMessage(R"({"t":"cmd","id":"h1","heater":{"temp":70}})");
    TEST_ASSERT_TRUE(r.fan.empty() && !r.heater.empty());
}

void test_settings_need_hello() {
    LinkSession s("secret", std::nullopt);
    TEST_ASSERT_TRUE(s.onMessage(R"({"t":"settings","propaneFullMM":230})").settings.empty());
    s.onMessage(R"({"t":"hello","token":"secret"})");
    TEST_ASSERT_EQUAL_STRING(R"({"t":"settings","propaneFullMM":230})",
                             s.onMessage(R"({"t":"settings","propaneFullMM":230})").settings.c_str());
}

void test_garbage_is_harmless() {
    LinkSession s("secret", std::nullopt);
    TEST_ASSERT_FALSE(s.onMessage("not json").welcome);
    TEST_ASSERT_FALSE(s.onMessage(R"({"t":"live","on":true})").welcome);
    TEST_ASSERT_FALSE(s.live());
}

// The Bluetooth backup: the phone names its install in hello, and reports the episodes it showed.
void test_install_and_told() {
    LinkSession s("tok", std::nullopt);
    TEST_ASSERT_EQUAL(-1, s.onMessage(R"({"t":"told","episode":3})").told);  // before hello: ignored
    s.onMessage(R"({"t":"hello","token":"tok","client":"phone","install":"abc-123"})");
    TEST_ASSERT_EQUAL_STRING("abc-123", s.install().c_str());
    TEST_ASSERT_EQUAL(3, s.onMessage(R"({"t":"told","episode":3})").told);
    TEST_ASSERT_EQUAL(-1, s.onMessage(R"({"t":"told"})").told);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_command_ids_in_the_log);
    RUN_TEST(test_split_and_join_at_common_mtus);
    RUN_TEST(test_split_refuses_what_cannot_fit);
    RUN_TEST(test_new_message_drops_an_incomplete_one);
    RUN_TEST(test_out_of_order_or_malformed_chunks_are_dropped);
    RUN_TEST(test_message_number_wraps);
    RUN_TEST(test_glance_layout);
    RUN_TEST(test_glance_unknowns);
    RUN_TEST(test_glance_fan);
    RUN_TEST(test_cmd_before_hello_is_refused);
    RUN_TEST(test_wrong_token_is_ignored);
    RUN_TEST(test_hello_then_live_and_commands);
    RUN_TEST(test_fan_commands_too);
    RUN_TEST(test_settings_need_hello);
    RUN_TEST(test_garbage_is_harmless);
    RUN_TEST(test_install_and_told);
    return UNITY_END();
}
