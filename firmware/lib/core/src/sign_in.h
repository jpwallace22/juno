#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "hmac.h"

/// Signing in over Bluetooth without sending the key (docs/MESSAGES.md, "Signing in"): each side proves it has it, over
/// everything said so far, both sides' random numbers included. Nothing overheard can be used again, there or anywhere.
namespace hub::signin {

using Key = juno::Digest;

/// 64 hex digits; nothing if it isn't that.
std::optional<Key> keyFrom(const std::string& hex);
std::string hex(const uint8_t* d, size_t n);

/// What both proofs cover: the exact bytes of `hello` and of `prove` without its proof, each with its length in front.
juno::Digest transcript(const std::string& hello, const std::string& prove);
/// The words in front make either side's proof useless as the other's.
juno::Digest hubProof(const Key& key, const juno::Digest& transcript);
juno::Digest appProof(const Key& key, const juno::Digest& transcript);
/// This sign-in's own, for the seals.
Key sealKey(const Key& key, const juno::Digest& transcript);

/// Every message from the app after its proof: 0x01, a count (4 bytes, little-endian), half an HMAC, and the JSON. The
/// count only goes up, so none can be made, changed or played again by someone in between.
constexpr char kSealed = 0x01;  // a plain message starts with "{"
constexpr size_t kSealBytes = 1 + 4 + 16;
std::string seal(const Key& sealKey, uint32_t count, const std::string& json);

class Opener {
public:
    explicit Opener(const Key& sealKey) : key_(sealKey) {}
    /// The JSON; nothing if the seal is wrong or the count isn't higher than the last.
    std::optional<std::string> open(const std::string& sealed);

private:
    Key key_;
    uint32_t last_ = 0;
};

}  // namespace hub::signin
