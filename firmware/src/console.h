#pragma once
#include <Arduino.h>

#include <functional>
#include <string>

/// Log and command line on USB serial and, while the hub is on the van Wi-Fi, on TCP port 23
/// (`nc junohub.local 23`). The Wi-Fi console avoids the S3's USB reopen quirk (docs/HUB.md, "Things that have bitten us").
namespace hub {

class Console : public Print {
public:
    void begin();
    void startNetwork();  // call once Wi-Fi is up
    void stopNetwork();
    /// Accepts a TCP client and reads lines from both inputs.
    void poll(const std::function<void(const std::string&)>& onLine);

    size_t write(uint8_t c) override;
    size_t write(const uint8_t* buf, size_t n) override;
};

extern Console console;

}  // namespace hub
