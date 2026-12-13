#pragma once
// The network, server and name this build uses (values from secrets.h). The bench build never joins
// Wi-Fi (mock data only, docs/HUB-FIRST.md §8.4); its own name keeps it from ever answering as the
// real hub over Bluetooth.
#include "secrets.h"

#define HUB_WIFI_SSID WIFI_SSID
#define HUB_WIFI_PASSWORD WIFI_PASSWORD
#define HUB_WIFI_ROUTER_MAC WIFI_ROUTER_MAC
#define HUB_SERVER_HOST SERVER_HOST
#define HUB_SERVER_PORT SERVER_PORT
#define HUB_SERVER_TLS SERVER_TLS

#ifdef HUB_BENCH
#define HUB_HOSTNAME "junohub-bench"
#else
#define HUB_HOSTNAME "junohub"
#endif

#ifdef HUB_BOARD_WAVESHARE
#define HUB_BOARD "waveshare"
#else
#define HUB_BOARD "devkit"
#endif
