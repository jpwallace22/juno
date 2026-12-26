package main

import (
	"regexp"
	"strings"
	"testing"
)

func TestColour(t *testing.T) {
	defer func(was bool) { colours = was }(colours)
	l := line{At: 100, Src: "hub", Lvl: "warn", Text: "cmd 3fa9c1d2: fan: no answer"}

	colours = false
	plain := []string{format(l), summaries(tap)[0]}
	colours = true
	coloured := []string{format(l), summaries(tap)[0]}

	for _, want := range []string{"\x1b[32mhub   \x1b[0m", "\x1b[33mWARN \x1b[0m", "cmd \x1b[1m3fa9c1d2\x1b[0m: fan"} {
		if !strings.Contains(coloured[0], want) {
			t.Errorf("%q is missing from %q", want, coloured[0])
		}
	}
	if !strings.Contains(coloured[1], "\x1b[31mFAILED: ") {
		t.Errorf("a failure isn't red: %q", coloured[1])
	}
	for i := range plain {
		if strings.Contains(plain[i], "\x1b") {
			t.Errorf("colour in plain text: %q", plain[i])
		}
		if got := regexp.MustCompile("\x1b\\[\\d*m").ReplaceAllString(coloured[i], ""); got != plain[i] {
			t.Errorf("colour changed the text: %q, want %q", got, plain[i])
		}
	}
}
