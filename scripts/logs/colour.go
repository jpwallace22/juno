package main

import (
	"os"
	"strings"
)

// The terminal's own 16 colours, so its theme decides how they look.
const (
	bold   = "1"
	dim    = "2"
	red    = "31"
	yellow = "33"
)

var srcColour = map[string]string{"phone": "36", "watch": "35", "server": "34", "hub": "32"} // cyan, magenta, blue, green

// colours: only on a terminal, so a file, grep or an agent gets plain text. NO_COLOR turns it off.
var colours = func() bool {
	out, err := os.Stdout.Stat()
	return err == nil && out.Mode()&os.ModeCharDevice != 0 && os.Getenv("NO_COLOR") == "" && os.Getenv("TERM") != "dumb"
}()

// paint colours s, if there's any to colour. Pad first: the codes count as characters.
func paint(code, s string) string {
	if !colours || code == "" || strings.TrimSpace(s) == "" {
		return s
	}
	return "\x1b[" + code + "m" + s + "\x1b[0m"
}

// badReset: the restarts the hub warns about (problem_catalog.cpp, kUnplannedResets).
func badReset(reason string) bool {
	return reason == "crash" || reason == "brownout" || strings.HasSuffix(reason, "watchdog")
}
