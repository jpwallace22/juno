// Signing in over Bluetooth, the seals on what an app sends, and telling when a press was made.
#include <ArduinoJson.h>
#include <unity.h>

#include <fstream>

#include "clock_offset.h"
#include "link_session.h"
#include "sign_in.h"
#include "waits.h"

using namespace hub;

namespace {
JsonDocument examples() {
    std::ifstream f(SIGN_IN_PATH);
    JsonDocument d;
    TEST_ASSERT_FALSE(bool(deserializeJson(d, f)));
    return d;
}
std::string hexOf(const juno::Digest& d) { return signin::hex(d.data(), d.size()); }
std::string bytesOf(const std::string& hex) {
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    return out;
}

const signin::Key kKey = *signin::keyFrom("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
const std::string kHello = R"({"t":"hello","n":"00112233445566778899aabbccddeeff","client":"phone","install":"I1"})";

/// An app's side, as JunoKit does it.
struct App {
    explicit App(const signin::Key& k = kKey) : key(k) {}
    signin::Key key, seals{};
    juno::Digest t{};
    uint32_t count = 0;

    /// The hub's `prove` arrived: whether it's the hub, and the proof to send.
    bool check(const std::string& hello, const std::string& prove) {
        const std::string json = prove.substr(0, prove.size() - 32);
        t = signin::transcript(hello, json);
        seals = signin::sealKey(key, t);
        return prove.substr(json.size()) == bytesOf(hexOf(signin::hubProof(key, t)));
    }
    std::string proof() const { return R"({"t":"proof","mac":")" + hexOf(signin::appProof(key, t)) + "\"}"; }
    std::string sealed(const std::string& json) { return signin::seal(seals, ++count, json); }
};

LinkSession::Hub hubSide(char n = 'a') { return {std::string(32, n), 1000, "boot"}; }

/// Signed in, with its session.
void signIn(LinkSession& s, App& app, char n = 'a') {
    const auto prove = s.onMessage(kHello, hubSide(n));
    TEST_ASSERT_FALSE(prove.welcome);
    TEST_ASSERT_FALSE(s.authed());
    TEST_ASSERT_TRUE(app.check(kHello, prove.immediate));
    TEST_ASSERT_TRUE(s.onMessage(app.proof()).welcome);
    TEST_ASSERT_TRUE(s.authed());
}

const char* kFan = R"({"t":"cmd","id":"f1","made":990,"fan":{"speed":3}})";
}  // namespace

void setUp() {}
void tearDown() {}

void test_shared_examples() {
    const JsonDocument d = examples();
    const auto key = signin::keyFrom(d["key"] | "");
    TEST_ASSERT_TRUE(key.has_value());
    const auto t = signin::transcript(d["hello"] | "", d["prove"] | "");
    TEST_ASSERT_EQUAL_STRING(d["transcript"], hexOf(t).c_str());
    TEST_ASSERT_EQUAL_STRING(d["hubProof"], hexOf(signin::hubProof(*key, t)).c_str());
    TEST_ASSERT_EQUAL_STRING(d["appProof"], hexOf(signin::appProof(*key, t)).c_str());
    const signin::Key seals = signin::sealKey(*key, t);
    TEST_ASSERT_EQUAL_STRING(d["sealKey"], hexOf(seals).c_str());
    signin::Opener opener(seals);
    int n = 0;
    for (JsonObjectConst m : d["sealed"].as<JsonArrayConst>()) {
        const std::string bytes = bytesOf(m["bytes"] | "");
        TEST_ASSERT_TRUE(signin::seal(seals, m["count"], m["json"] | "") == bytes);
        TEST_ASSERT_EQUAL_STRING(m["json"], opener.open(bytes).value_or("").c_str());
        n++;
    }
    TEST_ASSERT_EQUAL(3, n);
}

void test_the_right_key_signs_in() {
    LinkSession s("secret", kKey);
    App app;
    signIn(s, app);
    TEST_ASSERT_EQUAL_STRING("phone", s.client().c_str());
    TEST_ASSERT_EQUAL_STRING("I1", s.install().c_str());
    const auto r = s.onMessage(app.sealed(kFan));
    TEST_ASSERT_TRUE(r.runCommand);
    TEST_ASSERT_EQUAL_STRING(R"({"speed":3})", r.fan.c_str());
    TEST_ASSERT_TRUE(r.made == Millis(990));
}

void test_a_wrong_key_is_let_go_and_the_app_knows_the_hub() {
    LinkSession s("secret", kKey);
    App stranger(juno::sha256("a guess"));
    const auto prove = s.onMessage(kHello, hubSide());
    TEST_ASSERT_FALSE(stranger.check(kHello, prove.immediate));  // it's no hub of theirs
    const auto r = s.onMessage(stranger.proof());
    TEST_ASSERT_TRUE(r.letGo);
    TEST_ASSERT_FALSE(r.welcome || s.authed());
    TEST_ASSERT_TRUE(LinkSession("secret", std::nullopt).onMessage(kHello, hubSide()).letGo);  // a hub without a key
}

void test_the_hubs_own_proof_does_not_sign_in() {
    LinkSession s("secret", kKey);
    const std::string prove = s.onMessage(kHello, hubSide()).immediate, mac = prove.substr(prove.size() - 32);
    const auto r = s.onMessage(R"({"t":"proof","mac":")" +
                               signin::hex(reinterpret_cast<const uint8_t*>(mac.data()), mac.size()) + "\"}");
    TEST_ASSERT_TRUE(r.letGo && !s.authed());
}

void test_a_recording_is_no_use() {
    LinkSession s("secret", kKey);
    App app;
    signIn(s, app, 'a');
    const std::string proof = app.proof(), press = app.sealed(kFan);
    TEST_ASSERT_TRUE(s.onMessage(press).runCommand);
    TEST_ASSERT_FALSE(s.onMessage(press).runCommand);  // again, on the same connection

    LinkSession later("secret", kKey);
    later.onMessage(kHello, hubSide('b'));  // the hub's random number is new
    TEST_ASSERT_TRUE(later.onMessage(proof).letGo);
    TEST_ASSERT_FALSE(later.onMessage(press).runCommand);

    App again;
    signIn(later, again, 'c');
    TEST_ASSERT_FALSE(later.onMessage(press).runCommand);  // sealed for another sign-in
}

void test_a_proof_counts_once_and_only_after_hello() {
    LinkSession s("secret", kKey);
    App app;
    TEST_ASSERT_FALSE(s.onMessage(app.proof()).welcome);
    signIn(s, app);
    TEST_ASSERT_FALSE(s.onMessage(app.proof()).welcome);
}

void test_signed_in_with_the_key_only_sealed_messages_count() {
    LinkSession s("secret", kKey);
    App app;
    signIn(s, app);
    const auto r = s.onMessage(kFan);
    TEST_ASSERT_FALSE(r.runCommand);
    TEST_ASSERT_TRUE(r.immediate.find("not-authorized") != std::string::npos);
    TEST_ASSERT_TRUE(s.onMessage(R"({"t":"settings","keep":false})").settings.empty());
    std::string changed = app.sealed(kFan);
    changed[changed.size() - 4] = '9';
    TEST_ASSERT_FALSE(s.onMessage(changed).runCommand);
    const std::string first = app.sealed(kFan), second = app.sealed(kFan);
    TEST_ASSERT_TRUE(s.onMessage(second).runCommand);
    TEST_ASSERT_FALSE(s.onMessage(first).runCommand);                            // out of order
    TEST_ASSERT_FALSE(s.onMessage(std::string(1, signin::kSealed)).runCommand);  // cut short
}

void test_hello_again_starts_over() {
    LinkSession s("secret", kKey);
    App app;
    signIn(s, app);
    const std::string old = app.sealed(kFan);
    s.onMessage(kHello, hubSide('b'));  // Juno was restarted on a connection iOS kept
    TEST_ASSERT_FALSE(s.authed());
    TEST_ASSERT_FALSE(s.onMessage(old).runCommand);
    App restarted;
    signIn(s, restarted, 'c');
    TEST_ASSERT_TRUE(s.onMessage(restarted.sealed(kFan)).runCommand);
}

void test_an_older_app_still_signs_in() {
    LinkSession s("secret", kKey);
    TEST_ASSERT_TRUE(s.onMessage(R"({"t":"hello","token":"secret","client":"watch"})").welcome);
    const auto r = s.onMessage(R"({"t":"cmd","id":"f1","fan":{"speed":3}})");
    TEST_ASSERT_TRUE(r.runCommand && !r.made);
}

void test_late() {
    TEST_ASSERT_FALSE(isLate(10'000, 10'000));
    TEST_ASSERT_FALSE(isLate(10'000, 15'000));
    TEST_ASSERT_TRUE(isLate(10'000, 15'001));
    TEST_ASSERT_FALSE(isLate(15'000, 10'000));  // its clock a little ahead
    TEST_ASSERT_TRUE(isLate(15'001, 10'000));
}

void test_clock_offset() {
    ClockOffset c;
    TEST_ASSERT_FALSE(c.known() || c.ours(5'000'000));
    c.answered(1000, 5'000'000, 3500);  // took too long to go by
    TEST_ASSERT_FALSE(c.known());
    c.answered(1000, 5'000'900, 2800);
    c.answered(3000, 5'002'050, 3100);  // the quickest: theirs is 4,999,000 ahead
    c.answered(5000, 5'004'900, 6000);
    TEST_ASSERT_TRUE(c.ours(5'002'000) == Millis(3000));
    for (int i = 0; i < 4; i++) c.answered(10'000, 6'000'100, 10'200);  // the clock was put right since
    TEST_ASSERT_TRUE(c.ours(6'000'000) == Millis(10'000));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_shared_examples);
    RUN_TEST(test_the_right_key_signs_in);
    RUN_TEST(test_a_wrong_key_is_let_go_and_the_app_knows_the_hub);
    RUN_TEST(test_the_hubs_own_proof_does_not_sign_in);
    RUN_TEST(test_a_recording_is_no_use);
    RUN_TEST(test_a_proof_counts_once_and_only_after_hello);
    RUN_TEST(test_signed_in_with_the_key_only_sealed_messages_count);
    RUN_TEST(test_hello_again_starts_over);
    RUN_TEST(test_an_older_app_still_signs_in);
    RUN_TEST(test_late);
    RUN_TEST(test_clock_offset);
    return UNITY_END();
}
