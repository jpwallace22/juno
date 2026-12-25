#include "console.h"

#include <WiFi.h>

#include <mutex>

namespace hub {

Console console;

namespace {
constexpr uint16_t kPort = 23;
WiFiServer server(kPort);
WiFiClient client;
bool serverUp = false;
std::recursive_mutex mu;  // printf → write(buf) → write(c) can nest
std::string serialLine, tcpLine;

void feed(std::string& line, char c, const std::function<void(const std::string&)>& onLine) {
    if (c == '\n' || c == '\r') {
        if (!line.empty()) onLine(line);
        line.clear();
    } else if (line.size() < 80) {
        line += c;
    }
}
}  // namespace

void Console::begin() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);  // never block when no USB host is reading (the S3's own USB)
#endif                         // the Waveshare's console is a UART through a USB-serial chip, which never blocks
}

void Console::startNetwork() {
    std::lock_guard<std::recursive_mutex> lock(mu);
    if (serverUp) return;
    server.begin();
    server.setNoDelay(true);
    serverUp = true;
}

void Console::stopNetwork() {
    std::lock_guard<std::recursive_mutex> lock(mu);
    if (!serverUp) return;
    client.stop();
    server.end();
    serverUp = false;
}

void Console::poll(const std::function<void(const std::string&)>& onLine) {
    {
        std::lock_guard<std::recursive_mutex> lock(mu);
        if (serverUp && server.hasClient()) {
            client.stop();  // newest connection wins
            client = server.accept();
            client.setNoDelay(true);
            client.print("Juno Hub console · type help\r\n");
        }
    }
    while (Serial.available()) feed(serialLine, char(Serial.read()), onLine);
    while (true) {
        int c;
        {
            std::lock_guard<std::recursive_mutex> lock(mu);
            if (!client || !client.connected() || !client.available()) break;
            c = client.read();
        }
        feed(tcpLine, char(c), onLine);
    }
}

size_t Console::write(uint8_t c) { return write(&c, 1); }

size_t Console::write(const uint8_t* buf, size_t n) {
    std::lock_guard<std::recursive_mutex> lock(mu);
    Serial.write(buf, n);
    if (client && client.connected()) {
        // Telnet-style line endings for nc, sent as one chunk (not a packet per byte).
        std::string out;
        out.reserve(n + 8);
        for (size_t i = 0; i < n; i++) {
            if (buf[i] == '\n') out += '\r';
            out += char(buf[i]);
        }
        client.write(reinterpret_cast<const uint8_t*>(out.data()), out.size());
    }
    return n;
}

}  // namespace hub
