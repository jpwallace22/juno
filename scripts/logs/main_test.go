package main

import (
	"testing"
	"time"
)

func TestParseWhen(t *testing.T) {
	now := time.Date(2026, 12, 16, 13, 0, 0, 0, time.Local)
	cases := map[string]time.Time{
		"3h":               now.Add(-3 * time.Hour),
		"1d":               now.Add(-24 * time.Hour),
		"14:49":            time.Date(2026, 12, 15, 14, 49, 0, 0, time.Local), // still to come today: yesterday
		"9:05am":           time.Date(2026, 12, 16, 9, 5, 0, 0, time.Local),
		"2:49pm":           time.Date(2026, 12, 15, 14, 49, 0, 0, time.Local),
		"12pm":             time.Date(2026, 12, 16, 12, 0, 0, 0, time.Local),
		"yesterday 14:49":  time.Date(2026, 12, 15, 14, 49, 0, 0, time.Local),
		"2026-12-14 08:30": time.Date(2026, 12, 14, 8, 30, 0, 0, time.Local),
	}
	for in, want := range cases {
		got, err := parseWhen(in, now)
		if err != nil || !got.Equal(want) {
			t.Errorf("parseWhen(%q) = %v, %v; want %v", in, got, err, want)
		}
	}
	if _, err := parseWhen("soon", now); err == nil {
		t.Error("parseWhen(\"soon\") should fail")
	}
}
