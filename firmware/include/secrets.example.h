#pragma once
// Copy to secrets.h (gitignored) and fill in.
#include <cstdint>

// Victron SmartSolar "Instant Readout" key: VictronConnect → Product info → Instant readout details.
static const uint8_t VICTRON_KEY[16] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// Device addresses: run the scanner (pio device monitor) and copy them from its report.
#define BATTERY_MAC "00:00:00:00:00:00"
#define SOLAR_MAC   "00:00:00:00:00:00"
#define HEATER_MAC  "00:00:00:00:00:00"
#define PROPANE_MAC "00:00:00:00:00:00"
#define FRIDGE_MAC  "00:00:00:00:00:00"
#define FAN_MAC     "aa:bb:cc:dd:ee:ff"  // the VanTurtle board: Bluetooth is the chip's base address + 2

// Starlink Wi-Fi.
#define WIFI_SSID       "…"
#define WIFI_PASSWORD   "…"
#define WIFI_ROUTER_MAC "00:00:00:00:00:00"

// Juno server token (server/.dev.vars HUB_TOKEN).
#define HUB_TOKEN "…"

// Juno server: "juno-hub.<subdomain>.workers.dev", 443, TLS 1 (or the Mac running `wrangler dev`, 8787, 0).
#define SERVER_HOST "…"
#define SERVER_PORT 443
#define SERVER_TLS  1

// Password for firmware updates over Wi-Fi (same value in ota.ini).
#define OTA_PASSWORD "…"

// Juno's Bluetooth key, the same in Juno/Secrets.swift (64 hex digits: openssl rand -hex 32). It's proved, never sent, and
// opens nothing on the server.
#define BLUETOOTH_KEY "…"

// Juno app token (server/.dev.vars APP_TOKEN): a Juno from before the Bluetooth key sends it in `hello`.
#define APP_TOKEN "…"

// Shared by the hub and the fan's board (32 hex digits: openssl rand -hex 16): only someone who knows it
// can press the fan's buttons.
#define FAN_SECRET "…"
