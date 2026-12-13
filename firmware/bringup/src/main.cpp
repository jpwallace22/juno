// Bench test: scan the I2C bus, then read the SCD41 (CO2) and MPU-6050 (tilt) every 5 s.
// Board: Waveshare ESP32-S3-Touch-LCD-7 V1.2. I2C on GPIO8 (SDA) / GPIO9 (SCL), shared with the
// GT911 touch controller and the CH422G IO expander. Output on the UART1 USB-C port at 115200.
#include <Arduino.h>
#include <Wire.h>
#include <math.h>

constexpr int kSDA = 8, kSCL = 9;
constexpr uint8_t kSCD41 = 0x62, kMPU = 0x68;

// ---- Bus scan

const char* nameFor(uint8_t a) {
    if (a == kSCD41) return "SCD41 CO2 sensor";
    if (a == kMPU) return "MPU-6050 tilt sensor";
    if (a == 0x69) return "MPU-6050 (AD0 high?)";
    if (a == 0x5D || a == 0x14) return "GT911 touch (board)";
    if ((a >= 0x20 && a <= 0x27) || (a >= 0x30 && a <= 0x3F)) return "CH422G IO expander (board)";
    return "unknown";
}

void scan() {
    Serial.println("\nI2C scan (GPIO8 SDA, GPIO9 SCL):");
    int found = 0;
    for (uint8_t a = 0x08; a < 0x78; a++) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
            Serial.printf("  0x%02X  %s\n", a, nameFor(a));
            found++;
        }
    }
    Serial.printf("  %d device(s)\n", found);
}

// ---- SCD41 (Sensirion commands are 16-bit; every 16-bit word read back carries a CRC-8)

uint8_t crc8(const uint8_t* d) {
    uint8_t crc = 0xFF;
    for (int i = 0; i < 2; i++) {
        crc ^= d[i];
        for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
    }
    return crc;
}

bool scdCommand(uint16_t cmd) {
    Wire.beginTransmission(kSCD41);
    Wire.write(cmd >> 8);
    Wire.write(cmd & 0xFF);
    return Wire.endTransmission() == 0;
}

// Reads `n` words after a command; false on a missing reply or a bad CRC.
bool scdRead(uint16_t cmd, uint16_t* words, int n, int waitMs = 1) {
    if (!scdCommand(cmd)) return false;
    delay(waitMs);
    if (Wire.requestFrom(kSCD41, uint8_t(n * 3)) != n * 3) return false;
    for (int i = 0; i < n; i++) {
        uint8_t b[3] = {uint8_t(Wire.read()), uint8_t(Wire.read()), uint8_t(Wire.read())};
        if (crc8(b) != b[2]) return false;
        words[i] = (b[0] << 8) | b[1];
    }
    return true;
}

bool scdOK = false;

void scdBegin() {
    scdCommand(0x3F86);  // stop periodic measurement (in case it was left running)
    delay(500);
    uint16_t serial[3];
    if (!scdRead(0x3682, serial, 3)) {
        Serial.println("SCD41: no answer at 0x62");
        return;
    }
    Serial.printf("SCD41: serial %04X%04X%04X\n", serial[0], serial[1], serial[2]);
    scdOK = scdCommand(0x21B1);  // start periodic measurement: a new reading every 5 s
    Serial.println(scdOK ? "SCD41: measuring (first reading in ~5 s)" : "SCD41: start failed");
}

void scdPoll() {
    if (!scdOK) return;
    uint16_t ready;
    if (!scdRead(0xE4B8, &ready, 1)) { Serial.println("SCD41: read error"); return; }
    if ((ready & 0x07FF) == 0) { Serial.println("SCD41: no new reading yet"); return; }
    uint16_t m[3];
    if (!scdRead(0xEC05, m, 3)) { Serial.println("SCD41: read error"); return; }
    const float tC = -45 + 175.0f * m[1] / 65535;
    Serial.printf("SCD41:    CO2 %u ppm   %.1f °C (%.1f °F)   %.1f %% RH\n", m[0], tC, tC * 9 / 5 + 32,
                  100.0f * m[2] / 65535);
}

// ---- MPU-6050

bool mpuWrite(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(kMPU);
    Wire.write(reg);
    Wire.write(v);
    return Wire.endTransmission() == 0;
}

bool mpuRead(uint8_t reg, uint8_t* out, int n) {
    Wire.beginTransmission(kMPU);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(kMPU, uint8_t(n)) != n) return false;
    for (int i = 0; i < n; i++) out[i] = Wire.read();
    return true;
}

bool mpuOK = false;

void mpuBegin() {
    // Probe first: a failed register read on a missing device can leave the I2C driver stuck.
    Wire.beginTransmission(kMPU);
    if (Wire.endTransmission() != 0) {
        Serial.println("MPU-6050: no answer at 0x68");
        return;
    }
    uint8_t who = 0;
    if (!mpuRead(0x75, &who, 1)) {
        Serial.println("MPU-6050: no answer at 0x68");
        return;
    }
    // A genuine MPU-6050 says 0x68; clones often say something else but work the same.
    Serial.printf("MPU-6050: WHO_AM_I 0x%02X%s\n", who, who == 0x68 ? "" : " (not 0x68: likely a clone)");
    mpuOK = mpuWrite(0x6B, 0x00);  // wake up (it boots asleep)
    mpuWrite(0x1C, 0x00);          // accelerometer ±2 g
    mpuWrite(0x1B, 0x00);          // gyro ±250 °/s
}

void mpuPoll() {
    if (!mpuOK) return;
    uint8_t b[14];
    if (!mpuRead(0x3B, b, 14)) { Serial.println("MPU-6050: read error"); return; }
    auto s16 = [&](int i) { return int16_t((b[i] << 8) | b[i + 1]); };
    const float ax = s16(0) / 16384.0f, ay = s16(2) / 16384.0f, az = s16(4) / 16384.0f;
    const float tC = s16(6) / 340.0f + 36.53f;
    const float gx = s16(8) / 131.0f, gy = s16(10) / 131.0f, gz = s16(12) / 131.0f;
    const float roll = atan2f(ay, az) * 180 / M_PI;
    const float pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * 180 / M_PI;
    Serial.printf("MPU-6050: accel %+.3f %+.3f %+.3f g (total %.3f)   gyro %+.1f %+.1f %+.1f °/s\n", ax, ay, az,
                  sqrtf(ax * ax + ay * ay + az * az), gx, gy, gz);
    Serial.printf("          pitch %+.1f°  roll %+.1f°   chip %.1f °C\n", pitch, roll, tC);
}

// ----

void setup() {
    Serial.begin(115200);
    delay(1500);
    Serial.println("\n=== Juno bench test: Waveshare 7\" + SCD41 + MPU-6050 ===");
    Serial.printf("PSRAM %u KB, flash %u MB\n", ESP.getPsramSize() / 1024, ESP.getFlashChipSize() / (1024 * 1024));
    // Both lines should idle high (pulled up). A line stuck low means something is holding the bus.
    pinMode(kSDA, INPUT);
    pinMode(kSCL, INPUT);
    delay(5);
    Serial.printf("Bus idle: SDA %s, SCL %s\n", digitalRead(kSDA) ? "high" : "LOW",
                  digitalRead(kSCL) ? "high" : "LOW");
    if (!digitalRead(kSDA)) {
        // A device stuck mid-transfer lets go after up to 9 clock pulses.
        pinMode(kSCL, OUTPUT_OPEN_DRAIN);
        for (int i = 0; i < 16 && !digitalRead(kSDA); i++) {
            digitalWrite(kSCL, LOW);
            delayMicroseconds(10);
            digitalWrite(kSCL, HIGH);
            delayMicroseconds(10);
        }
        pinMode(kSCL, INPUT);
        delay(5);
        Serial.printf("After 16 clock pulses: SDA %s\n", digitalRead(kSDA) ? "high (was a stuck device)" : "still LOW (held by wiring or a device)");
    }
    Wire.begin(kSDA, kSCL, 100000);
    scan();
    scdBegin();
    mpuBegin();
}

void loop() {
    static uint32_t last = 0;
    if (millis() - last < 5000) return;
    last = millis();
    Serial.println();
    scdPoll();
    mpuPoll();
}
