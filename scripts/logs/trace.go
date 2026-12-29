package main

import (
	"flag"
	"fmt"
	"regexp"
	"sort"
	"strings"
	"time"
)

// Every line about a command starts "cmd <id>: ", on every side (docs/HUB.md, "Seeing what happened").
var about = regexp.MustCompile(`^cmd ([0-9a-z]{1,8}): `)

// The hub's last word on a command that worked.
var done = regexp.MustCompile(`: (fan: )?(done in |nothing to do)`)

func trace(args []string) {
	fs := flag.NewFlagSet("trace", flag.ExitOnError)
	since := fs.String("since", "", "from (as for the logs); default 14 days for one command, a day for the list")
	check(fs.Parse(args))
	id := shortID(fs.Arg(0))
	if *since == "" {
		*since = map[bool]string{true: "1d", false: "14d"}[id == ""]
	}
	from, err := parseWhen(*since, time.Now())
	check(err)
	server, token := config("VAN_TOKEN")
	lines := fetchLogs(server, token, from.Unix(), time.Now().Add(time.Hour).Unix())
	if id == "" {
		for _, s := range summaries(lines) {
			fmt.Println(s)
		}
		return
	}
	found := follow(lines, id)
	if len(found) == 0 {
		fail("nothing about %s since %s", id, from.Format("Mon Jan 2 15:04"))
	}
	for _, l := range found {
		fmt.Println(format(l))
	}
}

// shortID is the id as the logs show it: its first 8 letters and digits.
func shortID(id string) string {
	id = strings.ToLower(strings.TrimPrefix(strings.TrimSpace(id), "cmd "))
	id = regexp.MustCompile(`[^a-z0-9]`).ReplaceAllString(id, "")
	return id[:min(8, len(id))]
}

func idOf(l line) string {
	if m := about.FindStringSubmatch(l.Text); m != nil {
		return m[1]
	}
	return ""
}

// step orders lines of the same second, since clocks only go that fine: out through the app, the server and the hub, then
// how the app heard it went.
func step(l line) int {
	ended := strings.Contains(l.Text, ": no answer")
	for _, how := range []string{"done", "failed", "overtaken", "refused"} {
		ended = ended || strings.Contains(l.Text, ": "+how+" after ")
	}
	switch {
	case l.Src == "hub":
		return 2
	case l.Src == "server":
		return 1
	case ended:
		return 3
	}
	return 0
}

// follow returns one command's lines, in the order it travelled.
func follow(lines []line, id string) []line {
	var out []line
	for _, l := range lines {
		if idOf(l) == id {
			out = append(out, l)
		}
	}
	sort.SliceStable(out, func(a, b int) bool {
		if out[a].At != out[b].At {
			return out[a].At < out[b].At
		}
		return step(out[a]) < step(out[b])
	})
	return out
}

// summaries returns a line per command, oldest first: its id, what was asked, and "FAILED" with the
// last warning, unless the hub got it done after that (a press that needed a second try).
func summaries(lines []line) []string {
	var ids []string
	seen := map[string]bool{}
	for _, l := range lines {
		if id := idOf(l); id != "" && !seen[id] {
			seen[id] = true
			ids = append(ids, id)
		}
	}
	var out []string
	for _, id := range ids {
		of := follow(lines, id)
		asked, failed := of[0], ""
		for _, l := range of {
			if strings.Contains(l.Text, "{") && !strings.Contains(asked.Text, "{") {
				asked = l
			}
			if l.Src == "hub" && done.MatchString(l.Text) {
				failed = ""
			} else if l.Lvl != "info" {
				failed = "  " + paint(red, "FAILED: "+strings.TrimPrefix(l.Text, "cmd "+id+": "))
			}
		}
		out = append(out, fmt.Sprintf("%s  %s  %s%s", clockTime(of[0].At), paint(bold, fmt.Sprintf("%-8s", id)),
			strings.TrimPrefix(asked.Text, "cmd "+id+": "), failed))
	}
	return out
}
