package main

import (
	"strings"
	"testing"
)

// One tap away from the van, as the server returns it: the phone's lines arrive after the rest.
var tap = []line{
	{At: 100, Src: "server", Lvl: "info", Text: `cmd 3fa9c1d2: heater {"temp":70} from the phone, to the hub`},
	{At: 100, Src: "server", Lvl: "info", Text: "hub connected"},
	{At: 102, Src: "server", Lvl: "warn", Text: "cmd 3fa9c1d2: the hub answered: heater-not-responding"},
	{At: 101, Src: "server", Lvl: "info", Text: `cmd aaaa0001: fan {"speed":6} from the watch, to the hub`},
	{At: 100, Src: "hub", Lvl: "info", Text: `cmd 3fa9c1d2: heater {"temp":70} from the server`},
	{At: 102, Src: "hub", Lvl: "warn", Text: "cmd 3fa9c1d2: failed after 2.1 s: heater-not-responding"},
	{At: 102, Src: "phone", Lvl: "warn", Text: "cmd 3fa9c1d2: answered after 2.3 s: heater-not-responding"},
	{At: 100, Src: "phone", Lvl: "info", Text: "cmd 3fa9c1d2: sent to the server"},
}

func TestFollow(t *testing.T) {
	var got []string
	for _, l := range follow(tap, shortID("3FA9C1D2-0E1D-4586-9787-30944A426A07")) {
		got = append(got, l.Src)
	}
	if s := strings.Join(got, " "); s != "phone server hub hub server phone" {
		t.Errorf("order: %s", s)
	}
}

func TestSummaries(t *testing.T) {
	got := summaries(tap)
	if len(got) != 2 || !strings.Contains(got[0], `3fa9c1d2  heater {"temp":70}`) ||
		!strings.Contains(got[0], "FAILED: ") || strings.Contains(got[1], "FAILED") {
		t.Errorf("%q", got)
	}
}

func TestAPressTriedAgainIsNotAFailure(t *testing.T) {
	lines := []line{
		{At: 1, Src: "hub", Lvl: "info", Text: `cmd 1a2b0001: fan {"speed":6} from the hub's screen`},
		{At: 2, Src: "hub", Lvl: "warn", Text: "cmd 1a2b0001: fan: press 41 (button 2): no answer from its board"},
	}
	if got := summaries(lines); !strings.Contains(got[0], "FAILED: fan: press 41") {
		t.Errorf("%q", got)
	}
	lines = append(lines, line{At: 4, Src: "hub", Lvl: "info", Text: "cmd 1a2b0001: fan: done in 1.4 s, 3 presses"})
	if got := summaries(lines); strings.Contains(got[0], "FAILED") {
		t.Errorf("%q", got)
	}
}

func TestAllPages(t *testing.T) {
	// 12,000 lines, two a second, a page at a time as the server gives them.
	fetch := func(since int64) []line {
		var out []line
		for i := range 12000 {
			if at := int64(i / 2); at >= since && len(out) < page {
				out = append(out, line{At: at, Text: strings.Repeat("x", i%2+1)})
			}
		}
		return out
	}
	if got := len(allPages(0, fetch)); got != 12000 {
		t.Errorf("%d lines, want 12000", got)
	}
}
