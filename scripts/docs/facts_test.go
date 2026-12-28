package main

import (
	"os"
	"os/exec"
	"strings"
	"testing"
)

func TestValue(t *testing.T) {
	for s, want := range map[string]float64{
		"34": 34, "2,000": 2000, "15'000": 15000, "20_000": 20000, "5 min": 300, "2 min 10 s": 130, "2.5 min": 150, "7 days": 604800,
		"2 * kMinute + 10 * kSecond": 130, "kMinute": 60, "14 * 24 * 3600": 1209600, "5 * hub::kSecond": 5, "two": 2,
	} {
		if got, ok := value(s); !ok || !near(got, want) {
			t.Errorf("%q: %v, want %v", s, got, want)
		}
	}
}

// The real docs with a number changed: every fact notices, and so does every threshold in the notifications.
func TestFacts(t *testing.T) {
	root, err := exec.Command("git", "rev-parse", "--show-toplevel").Output()
	if err != nil {
		t.Fatal(err)
	}
	t.Chdir(strings.TrimSpace(string(root)))
	out, err := exec.Command("git", "ls-files", "-co", "--exclude-standard").Output()
	if err != nil {
		t.Fatal(err)
	}
	files := map[string]string{}
	for _, f := range strings.Fields(string(out)) {
		if b, err := os.ReadFile(f); err == nil && isText(f) {
			files[f] = string(b)
		}
	}
	found := func() string { return strings.Join(checkFacts(files), "\n") }
	if got := found(); got != "" {
		t.Fatalf("the docs as they are:\n%s", got)
	}
	for _, x := range []struct{ file, old, new, want string }{
		{"docs/MESSAGES.md", "A 34-byte summary", "A 31-byte summary", "glance's size"},
		{"scripts/README.md", "glance (34 bytes", "glance (31 bytes", "glance's size"},
		{"JunoKit/Sources/JunoKit/HubProtocol.swift", `"Glance"): 34 bytes`, `"Glance"): 31 bytes`, "glance's size"},
		{".claude/skills/hub-message/SKILL.md", "34-byte `glance`", "31-byte `glance`", "glance's size"},
		{core + "readings.cpp", "return 2 * kMinute + 10 * kSecond", "return 3 * kMinute", "dish's freshness"},
		{"docs/HUB.md", "On Wi-Fi for 10 min", "On Wi-Fi for 5 min", "time to prove itself"},
		{"docs/HUB.md", "hangs for 60 s", "hangs", "no longer says the watchdog"},
		{"docs/NOTIFICATIONS.md", "Below 20 % for 1 min", "Below 15 % for 1 min", "`battery-critical`"},
		{"docs/NOTIFICATIONS.md", "| 38 °F |", "| 39 °F |", "`fridge-warm`"},
		{core + "readings.h", "kAirBadPpm = 2000", "kAirBadPpm = 2500", "`air-bad`"},
	} {
		old := files[x.file]
		if !strings.Contains(old, x.old) {
			t.Errorf("%q isn't in %s", x.old, x.file)
			continue
		}
		files[x.file] = strings.Replace(old, x.old, x.new, 1)
		if got := found(); !strings.Contains(got, x.want) {
			t.Errorf("%s, %q: want %q in:\n%s", x.file, x.new, x.want, got)
		}
		files[x.file] = old
	}
}
