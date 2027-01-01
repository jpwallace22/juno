#include "aes.h"

#if defined(ESP_PLATFORM)
#include "mbedtls/aes.h"

bool juno::aes128EncryptBlock(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    bool ok =
        mbedtls_aes_setkey_enc(&ctx, key, 128) == 0 && mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, in, out) == 0;
    mbedtls_aes_free(&ctx);
    return ok;
}

#elif defined(__APPLE__)
#include <CommonCrypto/CommonCryptor.h>

bool juno::aes128EncryptBlock(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    size_t moved = 0;
    return CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, key, 16, nullptr, in, 16, out, 16, &moved) ==
           kCCSuccess;
}

#else
#include <openssl/evp.h>

bool juno::aes128EncryptBlock(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    int moved = 0;
    bool ok = ctx && EVP_EncryptInit_ex(ctx, EVP_aes_128_ecb(), nullptr, key, nullptr) == 1 &&
              EVP_CIPHER_CTX_set_padding(ctx, 0) == 1 && EVP_EncryptUpdate(ctx, out, &moved, in, 16) == 1 &&
              moved == 16;
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}
#endif
