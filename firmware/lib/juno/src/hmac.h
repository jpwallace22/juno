#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

/// SHA-256 and HMAC-SHA256: the chip's library on the hub, Apple's in the Mac tests, OpenSSL in Linux's (CI).
namespace juno {

using Digest = std::array<uint8_t, 32>;

Digest sha256(const std::string& data);
Digest hmacSha256(const Digest& key, const std::string& data);

/// Compares without stopping at the first difference, so timing doesn't reveal how much matched.
bool sameBytes(const uint8_t* a, const uint8_t* b, size_t n);

}  // namespace juno
