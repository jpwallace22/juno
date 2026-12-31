// Command logs reads the hub's and the server's log lines, and the hub's health over time, from the
// server (which keeps 100 days):
//
//	go run ./logs                         the last hour
//	go run ./logs -since 2:49pm           since a time today (yesterday if that's still to come)
//	go run ./logs -since "yesterday 14:49" -until 16:30
//	go run ./logs -since 3h -f            the last 3 hours, then follow
//	go run ./logs -src hub                only the hub's lines (or server)
//	go run ./logs -health -since 1d       hub health samples (every 5 min): uptime, memory, Wi-Fi; then the lowest memory of each build
//	go run ./logs trace 3fa9c1d2          one command, from the tap to the device and back
//	go run ./logs trace                   the last day's commands, with their ids
//
// Run from scripts/ (task logs -- …). The server and its tokens come from the repo's gitignored .env and
// server/.dev.vars, as for the other tasks.
package main

import (
	"bufio"
	"encoding/json"
	"flag"
	"fmt"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
)

type line struct {
	At   int64  `json:"at"`
	Src  string `json:"src"`
	Boot string `json:"boot"`
	Lvl  string `json:"lvl"`
	Text string `json:"text"`
}

func main() {
	if len(os.Args) > 1 && os.Args[1] == "trace" {
		trace(os.Args[2:])
		return
	}
	since := flag.String("since", "1h", `from: "3h", "30m", "1d", "14:49", "2:49pm", "yesterday 14:49", "2026-12-15 14:49"`)
	until := flag.String("until", "", "to (same forms); default now")
	follow := flag.Bool("f", false, "keep printing new lines")
	src := flag.String("src", "", "only hub, server, phone or watch")
	health := flag.Bool("health", false, "hub health samples instead of log lines")
	flag.Parse()

	server, token := config("VAN_TOKEN")
	from, err := parseWhen(*since, time.Now())
	check(err)
	to := time.Now().Add(time.Hour)
	if *until != "" {
		to, err = parseWhen(*until, time.Now())
		check(err)
	}

	if *health {
		server, token = config("APP_TOKEN")
		printHealth(server, token, from)
		return
	}
	last := from.Unix()
	seen := map[string]bool{}
	for {
		lines := fetchLogs(server, token, last, to.Unix())
		for _, l := range lines {
			key := fmt.Sprint(l.At, l.Src, l.Boot, l.Text)
			if seen[key] || (*src != "" && l.Src != *src) {
				continue
			}
			seen[key] = true
			fmt.Println(format(l))
			if l.At > last {
				last = l.At
			}
		}
		if !*follow {
			return
		}
		time.Sleep(5 * time.Second)
	}
}

func format(l line) string {
	lvl := "     "
	switch l.Lvl {
	case "warn":
		lvl = paint(yellow, "WARN ")
	case "error":
		lvl = paint(red, "ERROR")
	}
	text := l.Text
	if id := idOf(l); id != "" {
		text = "cmd " + paint(bold, id) + strings.TrimPrefix(text, "cmd "+id)
	}
	return fmt.Sprintf("%s  %s %s  %s", clockTime(l.At), paint(srcColour[l.Src], fmt.Sprintf("%-6s", l.Src)), lvl, text)
}

func clockTime(at int64) string { return paint(dim, time.Unix(at, 0).Format("Mon Jan _2 15:04:05")) }

// The server gives at most this many lines at a time, oldest first (server/src/copies.ts, MAX_LOG_READ).
const page = 5000

func fetchLogs(server, token string, since, until int64) []line {
	return allPages(since, func(from int64) []line {
		var r struct{ Lines []line }
		get(server+"/logs?since="+strconv.FormatInt(from, 10)+"&until="+strconv.FormatInt(until, 10), token, &r)
		return r.Lines
	})
}

// allPages asks again from the last line's second while pages come back full. That second's lines come twice.
func allPages(since int64, fetch func(since int64) []line) []line {
	var all []line
	seen := map[line]bool{}
	for {
		lines := fetch(since)
		for _, l := range lines {
			if !seen[l] {
				seen[l] = true
				all = append(all, l)
			}
		}
		if len(lines) < page || lines[len(lines)-1].At == since {
			return all
		}
		since = lines[len(lines)-1].At
	}
}

type healthSample struct {
	At int64          `json:"at"`
	H  map[string]any `json:"h"`
}

type buildLow struct {
	build   string
	low, up float64 // KB, and its longest time up in seconds: the lowest only means much after hours
}

// lowestByBuild is the least free internal RAM each hub build came to, in the order they were installed.
func lowestByBuild(samples []healthSample) []buildLow {
	var out []buildLow
	at := map[string]int{}
	for _, s := range samples {
		low, ok := s.H["heapLowKB"].(float64)
		if !ok {
			continue
		}
		up, _ := s.H["up"].(float64)
		build := buildOf(s)
		i, seen := at[build]
		if !seen {
			i = len(out)
			at[build] = i
			out = append(out, buildLow{build, low, up})
		}
		out[i].low, out[i].up = min(out[i].low, low), max(out[i].up, up)
	}
	return out
}

func buildOf(s healthSample) string {
	if b, ok := s.H["build"].(string); ok {
		return b
	}
	return "-"
}

func printHealth(server, token string, from time.Time) {
	var r struct{ Samples []healthSample }
	get(server+"/health/history?since="+strconv.FormatInt(from.Unix(), 10), token, &r)
	fmt.Println(paint(dim, "time            up        heap KB  lowest KB  Wi-Fi dBm  build     reset"))
	for _, s := range r.Samples {
		n := func(k string) string {
			if v, ok := s.H[k].(float64); ok {
				return strconv.FormatFloat(v, 'f', 0, 64)
			}
			return "-"
		}
		up := "-"
		if v, ok := s.H["up"].(float64); ok {
			up = (time.Duration(v) * time.Second).String()
		}
		reset, _ := s.H["reset"].(string)
		if badReset(reset) {
			reset = paint(red, reset)
		}
		fmt.Printf("%s  %-9s %-8s %-10s %-10s %-9s %s\n", paint(dim, time.Unix(s.At, 0).Format("Mon Jan _2 15:04")), up, n("heapKB"),
			n("heapLowKB"), n("wifi"), buildOf(s), reset)
	}
	fmt.Println(paint(dim, "\nbuild     lowest KB  longest up"))
	for _, b := range lowestByBuild(r.Samples) {
		fmt.Printf("%-9s %-10.0f %s\n", b.build, b.low, time.Duration(b.up)*time.Second)
	}
}

func get(u, token string, out any) {
	req, err := http.NewRequest("GET", u, nil)
	check(err)
	req.Header.Set("Authorization", "Bearer "+token)
	res, err := http.DefaultClient.Do(req)
	check(err)
	defer res.Body.Close()
	if res.StatusCode != 200 {
		fail("%s: %s (an older server? task server:deploy)", u[:strings.Index(u, "?")], res.Status)
	}
	check(json.NewDecoder(res.Body).Decode(out))
}

var (
	ago   = regexp.MustCompile(`^(\d+)([mhd])$`)
	clock = regexp.MustCompile(`^(\d{1,2})(?::(\d{2}))?\s*(am|pm)?$`)
)

// parseWhen reads "3h", "1d", "14:49", "2:49pm", "yesterday 14:49" or "2026-12-15 14:49" (local time).
func parseWhen(s string, now time.Time) (time.Time, error) {
	s = strings.ToLower(strings.TrimSpace(s))
	if m := ago.FindStringSubmatch(s); m != nil {
		n, _ := strconv.Atoi(m[1])
		unit := map[string]time.Duration{"m": time.Minute, "h": time.Hour, "d": 24 * time.Hour}[m[2]]
		return now.Add(-time.Duration(n) * unit), nil
	}
	if t, err := time.ParseInLocation("2006-01-02 15:04", s, time.Local); err == nil {
		return t, nil
	}
	day, explicit := now, false
	if rest, ok := strings.CutPrefix(s, "yesterday"); ok {
		day, explicit, s = now.AddDate(0, 0, -1), true, strings.TrimSpace(rest)
	}
	m := clock.FindStringSubmatch(s)
	if m == nil {
		return time.Time{}, fmt.Errorf("can't read %q as a time", s)
	}
	h, _ := strconv.Atoi(m[1])
	mi, _ := strconv.Atoi(m[2])
	if m[3] == "pm" && h < 12 {
		h += 12
	} else if m[3] == "am" && h == 12 {
		h = 0
	}
	t := time.Date(day.Year(), day.Month(), day.Day(), h, mi, 0, 0, time.Local)
	if !explicit && t.After(now) {
		t = t.AddDate(0, 0, -1) // a time still to come today means yesterday's
	}
	return t, nil
}

// config reads the server address (.env JUNO_SERVER) and a token (server/.dev.vars): the logs take the van's.
func config(name string) (server, token string) {
	read := func(path, key string) string {
		f, err := os.Open(filepath.Join("..", path))
		check(err)
		defer f.Close()
		sc := bufio.NewScanner(f)
		for sc.Scan() {
			if v, ok := strings.CutPrefix(sc.Text(), key+"="); ok {
				return strings.Trim(v, `"`)
			}
		}
		fail("%s: no %s", path, key)
		return ""
	}
	server = strings.TrimRight(read(".env", "JUNO_SERVER"), "/")
	if _, err := url.Parse(server); err != nil {
		fail("JUNO_SERVER: %v", err)
	}
	return server, read("server/.dev.vars", name)
}

func check(err error) {
	if err != nil {
		fail("%v", err)
	}
}

func fail(f string, a ...any) {
	fmt.Fprintf(os.Stderr, "logs: "+f+"\n", a...)
	os.Exit(1)
}
