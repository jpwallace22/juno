#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

/// Velit gasoline heater over GATT (FFE0 / notify FFE1 / write FFE2). Port of JunoKit/Velit.swift.
/// Command values go out exactly as given; no clamping or checks (docs/HUB.md, "Commands").
namespace juno::velit {

constexpr const char* kNamePrefix = "VELIT";

enum class Function : uint8_t {
    setMode = 0x00,
    startup = 0x01,
    shutdown = 0x02,
    setGear = 0x07,
    setTemp = 0x08,
    status = 0x0A,
    sensors = 0x0B,
    firmware = 0x6A,
};

/// 55 | LEN | 00000001 | 0000002D | FUNC | DATA | CHK16 (big-endian sum of all preceding bytes).
std::vector<uint8_t> frame(Function fn, const std::vector<uint8_t>& data = {0x00});

inline std::vector<uint8_t> statusQuery() { return frame(Function::status); }
inline std::vector<uint8_t> sensorQuery() { return frame(Function::sensors); }
inline std::vector<uint8_t> turnOn(bool thermostat) { return frame(Function::startup, {uint8_t(thermostat ? 2 : 1)}); }
inline std::vector<uint8_t> turnOff() { return frame(Function::shutdown); }
inline std::vector<uint8_t> setMode(bool thermostat) { return frame(Function::setMode, {uint8_t(thermostat ? 2 : 1)}); }
inline std::vector<uint8_t> setTemp(uint8_t t) { return frame(Function::setTemp, {t}); }
inline std::vector<uint8_t> setGear(uint8_t g) { return frame(Function::setGear, {g}); }

struct Reply {
    uint8_t function{};
    std::vector<uint8_t> payload;
};

/// Validates AA LEN addr(8) 53 46 FUNC DATA CHK16.
std::optional<Reply> unwrap(const uint8_t* b, size_t n);

struct Status {
    int fault = 0;
    bool thermostatMode = false;
    int gear = 0;
    int setTemp = 0;
    bool fahrenheit = false;
    int machineState = 0;
    int lowest() const { return fahrenheit ? 40 : 4; }  // the set temperatures it takes, in its unit
    int highest() const { return fahrenheit ? 99 : 37; }
    bool isOn() const { return machineState == 1 || machineState == 3; }
};

struct Sensors {
    int fault = 0;
    std::optional<double> supplyVolts;
    std::optional<int> roomTemp;  // in the heater's unit
    std::optional<int> altitude;
};

std::optional<Status> parseStatus(const std::vector<uint8_t>& p);
std::optional<Sensors> parseSensors(const std::vector<uint8_t>& p, bool fahrenheit);
const char* stateName(int state);
const char* faultName(int fault);  // nullptr for an unknown code

}  // namespace juno::velit
