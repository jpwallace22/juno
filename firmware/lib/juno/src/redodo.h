#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

/// Redodo / LiTime BMS over GATT (FFE0 / notify FFE1 / write FFE2). Port of JunoKit/Redodo.swift.
namespace juno::redodo {

constexpr const char* kNamePrefix = "R-12";
constexpr uint8_t kPollCommand[8] = {0x00, 0x00, 0x04, 0x01, 0x13, 0x55, 0xAA, 0x17};

struct Reading {
    double volts = 0, amps = 0;  // + charging
    int socPercent = 0;
    double remainingAh = 0;
    int capacityAh = 0;
    std::vector<int> cellMillivolts;
    int cellTempC = 0, mosfetTempC = 0;
    int cycles = 0, healthPercent = 0;
    uint32_t faultFlags = 0;
};

/// Collects notification chunks into complete, checksum-valid frames.
class FrameAssembler {
public:
    /// Returns true and fills `frame` when a complete valid frame is ready.
    bool append(const uint8_t* chunk, size_t n, std::vector<uint8_t>& frame);

private:
    std::vector<uint8_t> buf_;
};

std::optional<Reading> parse(const std::vector<uint8_t>& f);

}  // namespace juno::redodo
