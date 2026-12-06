#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

/// BTHome v2 (Shelly BLU H&T in the fridge). Port of JunoKit/BTHome.swift.
namespace juno::bthome {

constexpr uint16_t kServiceUUID = 0xFCD2;

struct Reading {
    std::optional<double> temperatureC, humidityPercent;
    std::optional<int> batteryPercent, packetID;
    bool buttonPressed = false;
};

enum class Error { none, tooShort, unsupportedVersion, encrypted };

struct Result {
    Error error = Error::none;
    Reading reading;
};

/// `d` is the service data for UUID 0xFCD2.
Result decode(const uint8_t* d, size_t n);

}  // namespace juno::bthome
