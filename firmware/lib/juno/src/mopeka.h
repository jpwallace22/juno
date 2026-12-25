#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

/// Mopeka Pro Check family (LPG, bottom-up). Port of JunoKit/Mopeka.swift (ESPHome's format).
namespace juno::mopeka {

constexpr uint16_t kCompanyID = 0x0059;

struct Reading {
    uint8_t sensorType = 0;
    double batteryVolts = 0;
    int temperatureC = 0;
    double levelMM = 0;
    int quality = 0;  // 0–3 stars
    bool syncPressed = false;
    char sensorID[7] = {};        // last 3 address bytes, hex
    double tiltX = 0, tiltY = 0;  // G

    bool levelTrusted() const { return quality >= 2; }
};

/// `p` is the manufacturer data after the 2-byte company ID (10 bytes).
std::optional<Reading> decode(const uint8_t* p, size_t n);

}  // namespace juno::mopeka
