package main

import (
	"strings"
	"testing"
)

// A small repo whose docs are right.
func repo() map[string]string {
	return map[string]string{
		"README.md":                                 "[hub](docs/HUB.md#roof-fan) [m](docs/MESSAGES.md) [n](docs/NOTIFICATIONS.md) `task test` `secrets.h`",
		"Taskfile.yml":                              "tasks:\n  test:\n    desc: x\n",
		"docs/HUB.md":                               "# The hub\n\n## Roof fan\n\nSee `lib/core/src/fan.h` and `fan.h`.\n",
		"docs/MESSAGES.md":                          "| `GET /logs` | x |\n| `snap` | x |\n\n## Snapshot\n\n`soc` `speed` `tz`\n",
		"docs/NOTIFICATIONS.md":                     "| `battery-low` | x |\n",
		"firmware/lib/core/src/fan.h":               "/// The fan (docs/HUB.md,\n/// \"Roof fan\").\n",
		"firmware/src/messages.cpp":                 `b["soc"] = 1;`,
		"firmware/lib/core/src/fan_messages.cpp":    `read(o, "speed", q.speed)`,
		"firmware/lib/core/src/hub_settings.cpp":    `return d["tz"] | "";`,
		"firmware/lib/core/src/problem_catalog.cpp": `add("battery-low", "Battery")`,
		"server/src/protocol.ts":                    `{ t: "snap" }`,
		"server/src/index.ts":                       `["/logs"]`,
	}
}

func TestDocs(t *testing.T) {
	ignored := func(p string) bool { return p == "secrets.h" }
	if got := check(repo(), ignored); len(got) > 0 {
		t.Fatalf("a right repo: %v", got)
	}
	for _, x := range []struct{ name, file, old, new, want string }{
		{"dead link", "README.md", "docs/MESSAGES.md", "docs/GONE.md", "docs/GONE.md, which doesn't exist"},
		{"dead anchor", "README.md", "#roof-fan", "#fan", "no such heading"},
		{"file renamed", "docs/HUB.md", "lib/core/src/fan.h", "lib/core/src/roof.h", "names lib/core/src/roof.h"},
		{"bare file name", "docs/HUB.md", "`fan.h`", "`roof.h`", "names roof.h"},
		{"task gone", "README.md", "task test", "task alerts", "`task alerts`"},
		{"heading renamed", "docs/HUB.md", "## Roof fan", "## Fan", `"Roof fan": no such heading`},
		{"by number", "firmware/lib/core/src/fan.h", ",\n/// \"Roof fan\"", " §4", "by section number"},
		{"private doc", "firmware/lib/core/src/fan.h", "docs/HUB.md", "docs/internal/PLAN.md", "docs/internal"},
		{"new field", "firmware/src/messages.cpp", "= 1;", `= 1; b["amps"] = 2;`, "field `amps`"},
		{"field gone", "firmware/src/messages.cpp", "soc", "charge", "describes `soc`"},
		{"new command field", "firmware/lib/core/src/fan_messages.cpp", ")", `) read(o, "lid", q)`, "command field `lid`"},
		{"new setting", "firmware/lib/core/src/hub_settings.cpp", `"";`, `""; d["keep"]`, "setting `keep`"},
		{"new endpoint", "server/src/index.ts", "]", `, "/cmd"]`, "endpoint `/cmd`"},
		{"endpoint gone", "docs/MESSAGES.md", "| `snap`", "| `GET /events` | x |\n| `snap`", "`/events`, which isn't"},
		{"new message", "server/src/protocol.ts", "}", `} { t: "beat" }`, "message `beat`"},
		{"new notification", "firmware/lib/core/src/problem_catalog.cpp", ")", `) add("fridge-warm", "Fridge")`, "notification `fridge-warm`"},
		{"notification gone", "docs/NOTIFICATIONS.md", "battery-low`", "battery-low`, `air-bad`", "`air-bad`, which isn't"},
		{"doc not listed", "README.md", "[n](docs/NOTIFICATIONS.md)", "", "doesn't list docs/NOTIFICATIONS.md"},
	} {
		files := repo()
		if !strings.Contains(files[x.file], x.old) {
			t.Fatalf("%s: %q isn't in %s", x.name, x.old, x.file)
		}
		files[x.file] = strings.Replace(files[x.file], x.old, x.new, 1)
		if got := strings.Join(check(files, ignored), "\n"); !strings.Contains(got, x.want) {
			t.Errorf("%s: want %q in:\n%s", x.name, x.want, got)
		}
	}
}
