#include "sign_in.h"

#include <string_view>

namespace hub::signin {

namespace {
std::string littleEndian(uint32_t v) {
    std::string out;
    for (int i = 0; i < 4; i++) out += char(uint8_t(v >> (8 * i)));
    return out;
}

std::string text(const juno::Digest& d) { return {reinterpret_cast<const char*>(d.data()), d.size()}; }

int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

constexpr std::string_view kSealedAs = "app";
juno::Digest sealOf(const Key& key, const std::string& count, const std::string& json) {
    return juno::hmacSha256(key, std::string(kSealedAs) + count + json);
}
}  // namespace

std::optional<Key> keyFrom(const std::string& hex) {
    Key key{};
    if (hex.size() != key.size() * 2) return std::nullopt;
    for (size_t i = 0; i < key.size(); i++) {
        const int hi = digit(hex[2 * i]), lo = digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return std::nullopt;
        key[i] = uint8_t(hi << 4 | lo);
    }
    return key;
}

std::string hex(const uint8_t* d, size_t n) {
    std::string out;
    for (size_t i = 0; i < n; i++) out += "0123456789abcdef"[d[i] >> 4], out += "0123456789abcdef"[d[i] & 15];
    return out;
}

juno::Digest transcript(const std::string& hello, const std::string& prove) {
    return juno::sha256(littleEndian(uint32_t(hello.size())) + hello + littleEndian(uint32_t(prove.size())) + prove);
}

juno::Digest hubProof(const Key& key, const juno::Digest& t) { return juno::hmacSha256(key, "juno hub 1" + text(t)); }
juno::Digest appProof(const Key& key, const juno::Digest& t) { return juno::hmacSha256(key, "juno app 1" + text(t)); }
Key sealKey(const Key& key, const juno::Digest& t) { return juno::hmacSha256(key, "juno seal 1" + text(t)); }

std::string seal(const Key& sealKey, uint32_t count, const std::string& json) {
    const std::string n = littleEndian(count);
    return kSealed + n + text(sealOf(sealKey, n, json)).substr(0, 16) + json;
}

std::optional<std::string> Opener::open(const std::string& sealed) {
    if (sealed.size() < kSealBytes || sealed[0] != kSealed) return std::nullopt;
    const std::string n = sealed.substr(1, 4);
    // What sealOf makes, in one piece that then becomes the answer: on the hub, a copy more is internal RAM.
    std::string json;
    json.reserve(kSealedAs.size() + n.size() + sealed.size() - kSealBytes);
    json.append(kSealedAs).append(n).append(sealed, kSealBytes);
    if (!juno::sameBytes(juno::hmacSha256(key_, json).data(), reinterpret_cast<const uint8_t*>(&sealed[5]), 16))
        return std::nullopt;
    json.erase(0, kSealedAs.size() + n.size());
    uint32_t count = 0;
    for (int i = 3; i >= 0; i--) count = count << 8 | uint8_t(n[size_t(i)]);
    if (count <= last_) return std::nullopt;
    last_ = count;
    return json;
}

}  // namespace hub::signin
