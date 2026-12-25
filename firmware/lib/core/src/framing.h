#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// Message framing for the hub's Bluetooth link (docs/MESSAGES.md, "Over Bluetooth"). A JSON message is split
/// into chunks that each fit one BLE write or notification; each chunk starts with a 3-byte header:
/// message number (0–255, wraps), chunk index (0-based), chunk count (1–255).
namespace hub::framing {

constexpr size_t kHeader = 3;
constexpr size_t kMaxMessage = 16 * 1024;  // bigger messages are refused (both ways)

/// Splits `message` into chunks of at most `maxChunk` bytes (header included; for a notification,
/// the link's MTU − 3). Empty if it can't fit in 255 chunks, exceeds kMaxMessage, or maxChunk ≤ 3.
std::vector<std::vector<uint8_t>> split(uint8_t number, const std::string& message, size_t maxChunk);

/// Joins chunks back into messages. Chunks of one message must arrive in order (BLE delivers them
/// in order on a link); a new message number while one is incomplete drops the incomplete one.
class Reassembler {
public:
    enum class Result { incomplete, done, dropped };
    /// Adds one chunk. On `done`, `out` holds the whole message. `dropped`: the chunk was malformed or
    /// out of order, or the message grew past kMaxMessage; the partial message is discarded.
    Result add(const uint8_t* chunk, size_t n, std::string& out);

private:
    bool active_ = false;
    uint8_t number_ = 0, next_ = 0, count_ = 0;
    std::string buf_;
};

}  // namespace hub::framing
