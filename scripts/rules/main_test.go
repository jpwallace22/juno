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
		{"Juno/Theme.swift", `static let card = Color(light: 0xFFFBF4, dark: 0x253021)`, false},
		{"firmware/src/ui.cpp", `lv_obj_set_style_bg_color(o, lv_color_hex(0x123456), 0);`, true},
		{"firmware/src/theme.h", `return lv_color_hex(0x123456);`, false},
		{"Juno/DashboardView.swift", `Text("Starlink")`, true},
		{"Juno/DashboardView.swift", `// Starlink's own app calls it "Starlink"`, false},
		{"firmware/lib/core/src/problem_catalog.cpp", `"The Starlink dish is offline"`, true},
		{"firmware/src/main.cpp", `log::info("Starlink: no answer");`, false},
	} {
		if got := len(broken(x.file, x.line)) > 0; got != x.breaks {
			t.Errorf("%s: %s: breaks a rule: %v, want %v", x.file, x.line, got, x.breaks)
		}
	}
}
