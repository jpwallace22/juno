package main

import "testing"

func TestRules(t *testing.T) {
	for _, x := range []struct {
		file, line string
		breaks     bool
	}{
		{"firmware/lib/core/src/fan.cpp", `#include <Arduino.h>`, true},
		{"firmware/lib/core/src/fan.cpp", `#include <cstdint>`, false},
		{"firmware/lib/core/src/fan_messages.h", `#include <ArduinoJson.h>`, false},
		{"firmware/src/ble_link.cpp", `#include <NimBLEDevice.h>`, false},
		{"fan-board/lib/board/src/press.h", `#include "esp_timer.h"`, true},
		{"Juno/Pieces.swift", `.fill(Color.gray.opacity(0.3))`, true},
		{"Juno/Pieces.swift", `Text(x).font(.system(size: 12))`, true},
		{"Juno/Pieces.swift", `Text(x).text(.state, .black).foregroundStyle(Theme.ink)`, false},
		{"Watch/WatchViews.swift", `.pill(Color.gray.opacity(0.25), height: 40)`, true},
		{"Watch/WatchViews.swift", `Text(x).font(.system(size: 40, weight: .bold))`, true},
		{"Watch/WatchViews.swift", `.system(size: size.rawValue, weight: weight, design: .rounded)`, false},
		{"Watch/WatchViews.swift", `Text(x).font(.footnote).foregroundStyle(Theme.muted)`, false},
		{"WatchWidgets/BatteryComplication.swift", `if old { return .gray }`, true},
		{"WatchWidgets/BatteryComplication.swift", `Text(x).foregroundStyle(.black)`, true},
		{"WatchWidgets/BatteryComplication.swift", `Text(x).foregroundStyle(.secondary)`, false},
		{"Juno/Theme.swift", `static let card = Color(light: 0xFFFBF4, dark: 0x253021)`, false},
		{"firmware/src/ui.cpp", `lv_obj_set_style_bg_color(o, lv_color_hex(0x123456), 0);`, true},
		{"firmware/src/theme.h", `return lv_color_hex(0x123456);`, false},
		{"Juno/DashboardView.swift", `Text("Starlink")`, true},
		{"Juno/DashboardView.swift", `// Starlink's own app calls it "Starlink"`, false},
		{"firmware/lib/core/src/problem_catalog.cpp", `"The Starlink dish is offline"`, true},
		{"Juno/HubBLE.swift", `hello(token: Secrets.serverVanToken)`, true},
		{"Watch/WatchHub.swift", `"Bearer \(Secrets.serverVanToken)"`, true},
		{"Juno/VanLink.swift", `"Bearer \(Secrets.serverVanToken)"`, false},
		{"Juno/HubBLE.swift", `hello(token: Secrets.serverAppToken)`, true},
		{"Juno/ServerRoute.swift", `token: String = Secrets.serverAppToken`, false},
		{"server/src/ram.ts", `import { AwsClient } from "aws4fetch";`, true},
		{"server/src/ram.ts", `import { AwsV4Signer } from "aws4fetch";`, false},
		{"firmware/src/main.cpp", `log::info("Starlink: no answer");`, false},
		{"Juno/DashboardView.swift", `URLSession.shared.dataTask(with: r)`, true},
		{"PhoneWidgets/VanWidget.swift", `var r = URLRequest(url: u)`, true},
		{"Juno/RemoteVan.swift", `var r = URLRequest(url: u)`, false},
		{"Watch/HomePage.swift", `import CoreBluetooth`, true},
		{"Juno/HubBLE.swift", `import CoreBluetooth`, false},
		{"Juno/Van.swift", `UserDefaults.standard.set(soc, forKey: "soc")`, true},
		{"Juno/Van.swift", `@AppStorage("soc") var soc = 0`, true},
		{"Shared/BatterySnapshot.swift", `UserDefaults(suiteName: appGroup)`, false},
		{"Juno/Van.swift", `import CoreLocation`, true},
		{"Juno/VanWeather.swift", `import WeatherKit`, false},
		{"firmware/src/messages.cpp", `#include "forecast.h"`, true},
		{"firmware/src/uplink.cpp", `d["sun"] = forecast.at(now).sun;`, true},
		{"firmware/src/insights.cpp", `Forecast* forecast = nullptr;`, false},
		{"firmware/src/main.cpp", `#include <HTTPClient.h>`, true},
		{"firmware/src/net.cpp", `WiFiClient client;`, true},
		{"firmware/src/uplink.cpp", `#include <WebSocketsClient.h>`, false},
		{"firmware/src/main.cpp", `auto* c = NimBLEDevice::createClient();`, true},
		{"firmware/src/gatt.cpp", `client_ = NimBLEDevice::createClient();`, false},
		{"firmware/src/history.cpp", `Preferences prefs;`, true},
		{"firmware/src/settings.cpp", `Preferences prefs;`, false},
		{"firmware/src/problem_watch.cpp", `Preferences prefs;`, false},
		{"server/src/lock.ts", `this.ctx.storage.sql.exec("SELECT 1")`, true},
		{"server/src/van.ts", `this.ctx.storage.sql.exec("SELECT 1")`, false},
		{"server/src/copies.ts", `this.p.sql.exec("SELECT 1")`, false},
		{"server/src/push.ts", `await fetch(url)`, true},
		{"server/src/settings.ts", `await fetch(url)`, true},
		{"server/src/delivery.ts", `await fetch(url)`, false},
		{"server/src/ram.ts", `await fetch(url)`, false},
	} {
		if got := len(broken(x.file, x.line)) > 0; got != x.breaks {
			t.Errorf("%s: %s: breaks a rule: %v, want %v", x.file, x.line, got, x.breaks)
		}
	}
}
