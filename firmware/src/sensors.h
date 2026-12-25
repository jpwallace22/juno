#pragma once
#include <string>

/// The new hub's own sensors on the Waveshare's I2C socket (the shared bus, i2c.h): SCD41 CO2,
/// temperature and humidity, and the MPU-6050's gravity vector. Writes them into the state store.
/// Waveshare build only.
namespace hub::sensors {

void begin();            // starts I2C and both sensors; a missing sensor is reported and skipped
void poll();             // call from loop()
std::string describe();  // one line for the report
/// "This is level": the tilt's last 30 s, averaged, becomes zero (saved in the settings). False: no reading yet.
bool setLevel(const char* by);

}  // namespace hub::sensors
