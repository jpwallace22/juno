#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

/// Victron "Instant Readout" (SmartSolar MPPT). Port of JunoKit/Victron.swift.
namespace juno::victron {

constexpr uint16_t kCompanyID = 0x02E1;

struct Solar {
    std::optional<int> chargeState, error;
    std::optional<double> volts, amps;
    std::optional<int> yieldWh, pvW;
    std::optional<double> loadAmps;
};

enum class Error { none, notInstantReadout, keyMismatch, notSolar, crypto };

struct Result {
    Error error = Error::none;
    uint16_t model = 0;
    Solar solar;
};

/// `p` is the manufacturer data after the 2-byte company ID.
Result decode(const uint8_t* p, size_t n, const uint8_t key[16]);

/// AES-128-CTR with a 128-bit little-endian counter starting at `iv` (encrypt == decrypt).
bool aesCtr(const uint8_t* in, size_t n, uint8_t* out, const uint8_t key[16], uint16_t iv);

const char* chargeStateName(int state);

}  // namespace juno::victron
