#include "hmac.h"

bool juno::sameBytes(const uint8_t* a, const uint8_t* b, size_t n) {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= uint8_t(a[i] ^ b[i]);
    return diff == 0;
}

#if defined(ESP_PLATFORM)
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"

juno::Digest juno::sha256(const std::string& data) {
    Digest out{};
    mbedtls_sha256(reinterpret_cast<const uint8_t*>(data.data()), data.size(), out.data(), 0);
    return out;
}

juno::Digest juno::hmacSha256(const Digest& key, const std::string& data) {
    Digest out{};
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key.data(), key.size(),
                    reinterpret_cast<const uint8_t*>(data.data()), data.size(), out.data());
    return out;
}

#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#include <CommonCrypto/CommonHMAC.h>

juno::Digest juno::sha256(const std::string& data) {
    Digest out{};
    CC_SHA256(data.data(), CC_LONG(data.size()), out.data());
    return out;
}

juno::Digest juno::hmacSha256(const Digest& key, const std::string& data) {
    Digest out{};
    CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), data.data(), data.size(), out.data());
    return out;
}

#else
#include <openssl/evp.h>
#include <openssl/hmac.h>

juno::Digest juno::sha256(const std::string& data) {
    Digest out{};
    EVP_Digest(data.data(), data.size(), out.data(), nullptr, EVP_sha256(), nullptr);
    return out;
}

juno::Digest juno::hmacSha256(const Digest& key, const std::string& data) {
    Digest out{};
    HMAC(EVP_sha256(), key.data(), int(key.size()), reinterpret_cast<const uint8_t*>(data.data()), data.size(),
         out.data(), nullptr);
    return out;
}
#endif
