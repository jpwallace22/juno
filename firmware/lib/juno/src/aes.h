#pragma once
#include <cstdint>

namespace juno {
/// One AES-128 block encryption (the building block for Victron's AES-CTR).
/// mbedTLS on the hub, CommonCrypto in native tests on the Mac, OpenSSL in those on Linux (CI).
bool aes128EncryptBlock(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
}
