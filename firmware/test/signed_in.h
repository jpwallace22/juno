#pragma once
// An app's side of signing in over Bluetooth, as JunoKit does it, for the tests.
#include <unity.h>

#include <string>

#include "link_session.h"
#include "sign_in.h"

inline std::string bytesOf(const std::string& hex) {
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    return out;
}
inline std::string hexOf(const juno::Digest& d) { return hub::signin::hex(d.data(), d.size()); }

inline const hub::signin::Key kKey =
    *hub::signin::keyFrom("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");

struct App {
    explicit App(const hub::signin::Key& k = kKey) : key(k) {}
    hub::signin::Key key, seals{};
    juno::Digest t{};
    uint32_t count = 0;

    /// The hub's `prove` arrived: whether it's the hub, and the proof to send.
    bool check(const std::string& hello, const std::string& prove) {
        const std::string json = prove.substr(0, prove.size() - 32);
        t = hub::signin::transcript(hello, json);
        seals = hub::signin::sealKey(key, t);
        return prove.substr(json.size()) == bytesOf(hexOf(hub::signin::hubProof(key, t)));
    }
    std::string proof() const { return R"({"t":"proof","mac":")" + hexOf(hub::signin::appProof(key, t)) + "\"}"; }
    std::string sealed(const std::string& json) { return hub::signin::seal(seals, ++count, json); }
};

/// `n`: stands for the hub's random number.
inline hub::LinkSession::Hub hubSide(char n = 'a') { return {std::string(32, n), 1000, "boot"}; }

/// Signs `app` in to `s` with this `hello`.
inline void signIn(hub::LinkSession& s, App& app, const std::string& hello, char n = 'a') {
    const auto prove = s.onMessage(hello, hubSide(n));
    TEST_ASSERT_FALSE(prove.welcome);
    TEST_ASSERT_FALSE(s.authed());
    TEST_ASSERT_TRUE(app.check(hello, prove.immediate));
    TEST_ASSERT_TRUE(s.onMessage(app.proof()).welcome);
    TEST_ASSERT_TRUE(s.authed());
}
