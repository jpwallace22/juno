// Command rules checks the rules in CLAUDE.md that a script can: the hub's core stays free of hardware, colours come from
// design/tokens.json, what a person reads says "Space Beam", and the van's token stays off Bluetooth.
//
//	task lint:rules
package main

import (
	"fmt"
	"os"
	"os/exec"
	"regexp"
	"strings"
)

type rule struct {
	files *regexp.Regexp // where it holds
	but   *regexp.Regexp // except here
	line  *regexp.Regexp // a line that breaks it
	why   string
}

var re = regexp.MustCompile

var rules = []rule{
	{
		files: re(`^(firmware/lib/(core|juno|fanlink)|fan-board/lib)/.*\.(h|cpp)$`),
		line:  re(`#include\s*[<"](Arduino\.h|WiFi|Preferences|NimBLE|lvgl|esp_|driver/|freertos/|nvs|host/|Wire)`),
		why:   "hardware in the part that's tested on the Mac; it belongs in src/",
	},
	{
		files: re(`^(Juno|PhoneWidgets|Watch|WatchWidgets|Shared)/.*\.swift$`),
		but:   re(`^Juno/Theme\.swift$`),
		line:  re(`\bColor\.(gray|red|green|blue|orange|yellow|white|black|brown|teal|mint|cyan|indigo|purple|pink)\b|\bColor\((red|white|hue|light):|\.system\(size: \d|[ (]\.(gray|red|green|blue|orange|yellow|white|brown|mint|cyan|indigo|purple|pink)\b|\(\.black\b`),
		why:   "a colour or size of its own; use Theme (design/tokens.json)",
	},
	{
		files: re(`^firmware/src/.*\.(h|cpp)$`),
		but:   re(`^firmware/src/(theme\.h|pictures\.cpp|fonts/.*)$`),
		line:  re(`\blv_color_(hex3?|make|white|black)\(|\blv_palette_`),
		why:   "a colour of its own; use theme.h (design/tokens.json)",
	},
	{
		files: re(`^((Juno|PhoneWidgets|Watch|WatchWidgets|Shared|JunoKit/Sources)/.*\.swift|firmware/(src/.*_(page|view)|src/ui|lib/core/src/.*)\.(h|cpp))$`),
		but:   re(`^firmware/lib/core/src/starlink_account\.cpp$`), // the name of Starlink's cookie; nobody reads it
		line:  re(`"[^"]*(Starlink|[Dd]iesel)[^"]*"`),
		why:   `people read "Space Beam", and the heater burns gasoline`,
	},
	{
		files: re(`\.swift$`),
		but:   re(`^Juno/VanLink\.swift$`),
		line:  re(`\bserverVanToken\b`),
		why:   "the van's token goes to the server only, from VanLink: over Bluetooth it could be overheard",
	},
	{
		files: re(`^server/src/.*\.ts$`),
		line:  re(`\bAwsClient\b`),
		why:   "its fetch sends again on an error, so one tap could unlock the van twice; sign with AwsV4Signer",
	},
}

// broken returns the lines of a file that break a rule, as "file:line: why".
func broken(file, text string) []string {
	var out []string
	for _, r := range rules {
		if !r.files.MatchString(file) || (r.but != nil && r.but.MatchString(file)) {
			continue
		}
		for i, l := range strings.Split(text, "\n") {
			if code := strings.TrimSpace(l); strings.HasPrefix(code, "//") {
				continue
			}
			if r.line.MatchString(l) {
				out = append(out, fmt.Sprintf("%s:%d: %s\n\t%s", file, i+1, r.why, strings.TrimSpace(l)))
			}
		}
	}
	return out
}

func main() {
	root, err := exec.Command("git", "rev-parse", "--show-toplevel").Output()
	fail(err)
	fail(os.Chdir(strings.TrimSpace(string(root))))
	out, err := exec.Command("git", "ls-files", "-co", "--exclude-standard").Output()
	fail(err)
	n := 0
	for _, f := range strings.Fields(string(out)) {
		b, err := os.ReadFile(f)
		if err != nil {
			continue // deleted, not committed yet
		}
		for _, p := range broken(f, string(b)) {
			fmt.Println(p)
			n++
		}
	}
	if n > 0 {
		os.Exit(1)
	}
	fmt.Println("rules: ok")
}

func fail(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "rules:", err)
		os.Exit(1)
	}
}
