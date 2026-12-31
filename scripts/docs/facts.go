package main

import (
	"regexp"
	"sort"
	"strconv"
	"strings"
)

// A fact is a number the docs state and the code sets.
type fact struct {
	what string
	file string // where the code sets it
	code string // its value there, as the first group: "5 * kMinute", "14 * 24 * 3600", "15'000"
	unit float64
	doc  string // the doc that must say it, or "" for wherever it's said, comments included
	says string // how it's said, with <N> for the number and its unit
}

const (
	core  = "firmware/lib/core/src/"
	ms    = 0.001 // of a second
	secs  = 1
	mins  = 60
	plain = 1 // a count
)

// <N> in `says`: "34", "2,000", "5 min", "2 min 10 s", "7 days".
const number = `(\d[\d,.]*(?:[  ]?(?:s|min|h|days?)\b(?: \d+ (?:s|min)\b)?)?)`

var facts = []fact{
	{"glance's size", core + "glance.h", `kGlanceSize = (\d+)`, plain, "", `(?i)(?:\bglance\b[^.|]{0,40}?|summary[^.|]{0,20}?)\(?<N>[ -]bytes?\b`},
	{"glance's size", core + "glance.h", `kGlanceSize = (\d+)`, plain, "", `\b<N>-byte (?:little-endian |read-only )?(?:.glance.|summary)`},

	{"battery's freshness", core + "readings.cpp", `case Device::heater: return ([^;]+);`, secs, hubDoc, `\| Battery, heater \|[^|]*\|[^|]*\| <N> \|`},
	{"solar's freshness", core + "readings.cpp", `case Device::fan: return ([^;]+);`, secs, hubDoc, `\| Solar \|[^|]*\|[^|]*\| <N> \|`},
	{"fan's freshness", core + "readings.cpp", `case Device::fan: return ([^;]+);`, secs, hubDoc, `\| Roof fan \|[^|]*\|[^|]*\| <N> \|`},
	{"propane's freshness", core + "readings.cpp", `case Device::fridge: return ([^;]+);`, secs, hubDoc, `\| Propane, fridge \|[^|]*\|[^|]*\| <N> \|`},
	{"dish's freshness", core + "readings.cpp", `case Device::dish: return ([^;]+);`, secs, hubDoc, `\| Space Beam \(the dish\) \|[^|]*\|[^|]*\| <N> \|`},
	{"data usage's freshness", core + "readings.cpp", `case Device::usage: return ([^;]+);`, secs, hubDoc, `\| Space Beam's data usage \|[^|]*\|[^|]*\| <N> \|`},
	{"air's freshness", core + "readings.cpp", `case Device::air: return ([^;]+);`, secs, hubDoc, `\| Air \(CO₂\), tilt \|[^|]*\|[^|]*\| <N>; `},
	{"tilt's freshness", core + "readings.cpp", `case Device::tilt: return ([^;]+);`, secs, hubDoc, `\| Air \(CO₂\), tilt \|[^|]*\|[^|]*\| [^|;]+; <N> \|`},
	{"reading while watching", core + "modes.h", `kWatchingReadEvery = ([^;]+);`, secs, hubDoc, `\| Held, and read every <N> \|`},
	{"idle visit", core + "modes.h", `kIdleVisitEvery = ([^;]+);`, secs, hubDoc, `\| Visited every <N>,`},
	{"wait before idle", core + "modes.h", `kWatchGrace = ([^;]+);`, secs, hubDoc, `\| <N> after the last watcher leaves`},
	{"retry of a held device", "firmware/src/main.cpp", `kHoldRetryEvery = ([^;]+);`, secs, hubDoc, `after <N> when watching`},
	{"wait for the heater to change", core + "heater_target.h", `kTakesWithin = ([^;]+);`, secs, hubDoc, `until it shows, for up to <N>:`},
	{"presses kept", core + "press_list.h", `kKept = (\d+)`, plain, messages, "`presses`, the last <N> for"},
	{"time to connect", "firmware/src/gatt.cpp", `kConnectTimeoutMs = (\d+)`, ms, hubDoc, `\(<N> if that fails\)`},
	{"dish's idle interval", "firmware/src/dish.cpp", `kStatusEvery = ([^;]+);`, secs, hubDoc, `every (minute); its history`},
	{"dish's history", "firmware/src/dish.cpp", `kHistoryEvery = ([^;]+);`, secs, hubDoc, `its history every <N>`},
	{"data usage's interval", core + "usage.h", `kEvery = ([^,]+),`, secs, hubDoc, `Every <N> while Space Beam is online`},
	{"data usage once refused", core + "usage.h", `kOnceEnded = ([^;]+);`, secs, hubDoc, `then tries every <N>`},
	{"server retry", "firmware/src/uplink.cpp", `setReconnectInterval\(([\d']+)\)`, ms, hubDoc, `It retries every <N>`},
	{"snapshots to the server", "firmware/src/uplink.cpp", `kBeatEvery = ([^;]+);`, secs, hubDoc, `sends a snapshot every <N>`},
	{"live snapshots", "firmware/src/uplink.cpp", `kSnapEvery = ([^;]+);`, secs, messages, "\\| `snap` \\| The same \\| Every <N> while"},
	{"beats", "firmware/src/uplink.cpp", `kBeatEvery = ([^;]+);`, secs, messages, "\\| `beat` \\|[^|]*\\| Every <N> \\|"},
	{"history rows a message", "firmware/src/uplink.cpp", `kRowsPerMessage = (\d+)`, plain, messages, `\(#history-row\)\), up to <N> \|`},
	{"history on the hub", core + "sample.h", `kHistoryCapacity = ([^;]+);`, mins, hubDoc, `One row a minute for <N>`},
	{"battery running out, amber", core + "readings.h", `kRunOutLowHours = (\d+);`, 3600, messages, "`low` at <N> or less"},
	{"battery running out, red", core + "readings.h", `kRunOutCriticalHours = (\d+);`, 3600, messages, "`critical` at <N> or less"},
	{"battery running out, amber", core + "readings.h", `kRunOutLowHours = (\d+);`, 3600, hubDoc, `amber from <N> away`},
	{"battery running out, red", core + "readings.h", `kRunOutCriticalHours = (\d+);`, 3600, hubDoc, `red from <N> \(`},
	{"battery running out, the date alone", core + "readings.h", `kRunOutDateHours = ([^;]+);`, 3600, messages, `"Jan 8" from <N> on`},
	{"old forecast", core + "readings.h", `kForecastOldS = ([^;]+);`, secs, messages, `the weather it rests on is <N> old`},
	{"weather's hours, hub", core + "forecast.h", `kMost = (\d+);`, plain, messages, `At most <N> hours`},
	{"weather's hours, phone", "JunoKit/Sources/JunoKit/Weather.swift", `most = (\d+)`, plain, messages, `none or over <N> hours`},
	{"weather's age", "JunoKit/Sources/JunoKit/Weather.swift", `old: TimeInterval = (.+)`, secs, messages, `only if the hub's is <N> old`},
	{"weather's age", "JunoKit/Sources/JunoKit/Weather.swift", `old: TimeInterval = (.+)`, secs, architecture, `beside the van and at most every <N>`},
	{"weather's age", "JunoKit/Sources/JunoKit/Weather.swift", `old: TimeInterval = (.+)`, secs, architecture, `asks Apple only when that's <N>`},
	{"weather after a failure", "JunoKit/Sources/JunoKit/Weather.swift", `again: TimeInterval = (.+)`, secs, messages, `After a failure the phone waits <N>`},
	{"days gone by after a failure", "JunoKit/Sources/JunoKit/Weather.swift", `pastAgain: TimeInterval = (.+)`, secs, messages, `it tries again after <N>`},
	{"battery empty", core + "run_out.h", `kEmptyPct = (\d+)`, plain, hubDoc, `It counts down to <N> %`},
	{"battery off empty", core + "run_out.h", `kAboveEmptyPct = (\d+)`, plain, hubDoc, `until the battery is over <N> % again`},
	{"weather for never", core + "run_out.h", `kNeverNeedsHours = (\d+) \* 24`, plain, hubDoc, `takes at least <N> days of forecast`},
	{"answer holds", core + "run_out.h", `kHoldS = (\d+) \* 60`, plain, hubDoc, `has to last <N> min`},
	{"sun steps", core + "panel_model.h", `kSteps = (\d+)`, plain, hubDoc, `how high the sun is \(<N> steps\)`},
	{"cloud steps", core + "panel_model.h", `kBands = (\d+)`, plain, hubDoc, `how cloudy it is \(<N> steps\)`},
	{"newest day", core + "use_model.h", `kNewest = 0\.(\d+)f`, plain, hubDoc, `The newest day counts <N> %`},
	{"use carried", core + "use_model.h", `kCarriedH = (\d+)`, plain, hubDoc, `fading over <N> hours`},
	{"use relearned", core + "use_model.h", `kCatchUpH = (\d+) \* 24`, plain, hubDoc, `learns from the <N> days of history`},
	{"a good hour", core + "use_model.h", `kGood = (\d+)`, plain, hubDoc, `with at least <N> good minutes`},
	{"flash kept free", core + "forecast.h", `kFlashKeepFree = (\d+) \* 1024`, plain, hubDoc, `only if <N> KB stays free`},
	{"dish's watts too old", core + "sample.cpp", `kStaleDishWattsS = ([^;]+);`, secs, hubDoc, `Unknown once that read is over <N> old`},
	{"log lines on the hub", "firmware/src/log.cpp", `kCapacity = (\d+)`, plain, hubDoc, `kept while offline, up to <N> \(`},
	{"log lines in an app", "JunoKit/Sources/JunoKit/LogQueue.swift", `kept = (\d+)`, plain, hubDoc, `The apps keep <N> each`},
	{"fan board's events", "fan-board/lib/board/src/notes.h", `kKept = (\d+)`, plain, hubDoc, `keeps its last <N> events`},
	{"memory samples", "firmware/src/memory_watch.cpp", `kEvery = ([^;]+);`, secs, hubDoc, `is noted every <N>`},
	{"memory's floor", core + "memory_record.h", `kMemoryFloorKB = (\d+)`, plain, hubDoc, `The first time less than <N> KB`},
	{"background refresh", "JunoKit/Sources/JunoKit/RefreshTime.swift", `all: TimeInterval = (\d+)`, secs, hubDoc, `gives up after <N> in all`},
	{"waits worth a line", core + "longest_waits.h", `kWorthALine = (\d+)`, plain, hubDoc, `if any passed <N> ms`},
	{"watchdog", "firmware/src/ota.cpp", `kWatchdogMs = ([\d']+)`, ms, hubDoc, `hangs for <N>`},
	{"time to prove itself", "firmware/src/ota.cpp", `HUB_PROVE_WITHIN_MIN (\d+)`, mins, hubDoc, `On Wi-Fi for <N> without`},
	{"crash builds kept", "Taskfile.yml", `builds -name '\*\.elf' -mtime \+(\d+)`, 86400, hubDoc, `by its fingerprint for <N>`},

	{"apps at a time", "firmware/src/ble_link.cpp", `kMaxClients = (\d+)`, plain, messages, `takes (two) apps at a time`},
	{"framing's header", core + "framing.h", `kHeader = (\d+)`, plain, messages, `each with <N> bytes in front`},
	{"history on the server", "server/src/copies.ts", `KEEP_HISTORY_MIN = ([^;]+);`, mins, messages, `<N> of history`},
	{"history a request", "server/src/copies.ts", `MAX_HISTORY_ROWS = ([^;]+);`, mins, messages, `at most <N>' worth`},
	{"minutes a request", "server/src/van.ts", `MAX_MINUTES = (\d+)`, plain, messages, "with `at`, up to <N> minutes"},
	{"logs on the server", "server/src/copies.ts", `KEEP_LOGS_S = ([^;]+);`, secs, messages, `<N> of logs`},
	{"log lines on the server", "server/src/copies.ts", `MAX_LOG_LINES = ([\d_]+)`, plain, messages, `at most <N> lines\)`},
	{"log lines a request", "server/src/copies.ts", `MAX_LOG_READ = ([\d_]+)`, plain, messages, "`until`, at most <N> \\|"},
	{"health samples", "server/src/copies.ts", `HEALTH_EVERY_S = ([^;]+);`, secs, messages, "from `since`, one every <N>"},
	{"problems kept", "server/src/delivery.ts", `KEEP_PROBLEMS_S = ([^;]+);`, secs, messages, `for <N> after it\.`},
	{"problems kept", "server/src/delivery.ts", `KEEP_PROBLEMS_S = ([^;]+);`, secs, architecture, `until <N> after the problem`},
	{"live after the last app", "server/src/times.ts", `watched: ([\d_]+)`, ms, messages, "turns `live` on; <N> after"},
	{"cut-off presses", "server/src/times.ts", `pressOver: ([\d_]+)`, ms, notifications, `looks for such presses <N> after`},
	{"late press", "server/src/times.ts", `reach: ([\d_]+)`, ms, messages, `Tapped over <N> before`},
	{"Ram's sign-in", "server/src/lock.ts", `signIn: ([\d_]+)`, ms, messages, `No sign-in to Ram within <N>\.`},
	{"remote start", "server/src/lock.ts", `START_S = ([^;]+);`, secs, messages, `Unix seconds: <N> after Ram`},
	{"Bluetooth steady", "JunoKit/Sources/JunoKit/LinkChoice.swift", `steadyAfter: TimeInterval = (\d+)`, secs, messages, `once Bluetooth has held for <N>`},
	{"Bluetooth silent", "JunoKit/Sources/JunoKit/Waits.swift", `heardLately: TimeInterval = (\d+)`, secs, messages, `is silent for <N>:`},
	{"hub heard", "JunoKit/Sources/JunoKit/Waits.swift", `heardLately: TimeInterval = (\d+)`, secs, messages, `heard under <N> ago`},
	{"late press, hub", "firmware/lib/core/src/waits.h", `kPressReach = ([^;]+);`, secs, messages, `Made over <N>\s`},
	{"late press, apps", "JunoKit/Sources/JunoKit/Waits.swift", `reach: TimeInterval = (\d+)`, secs, messages, `can't be sent within <N>`},
	{"late press, unsent", "JunoKit/Sources/JunoKit/Waits.swift", `reach: TimeInterval = (\d+)`, secs, messages, `suspended first and it's over <N> old`},
	{"Bluetooth sign-in", "Juno/HubBLE.swift", `signInWithin: TimeInterval = (\d+)`, secs, messages, `Not signed in <N> after`},
	{"live view's ping", "JunoKit/Sources/JunoKit/LinkChoice.swift", `askAfter: TimeInterval = (\d+)`, secs, messages, `after <N> with nothing heard`},
	{"ping's answer", "JunoKit/Sources/JunoKit/LinkChoice.swift", `static let answerWithin: TimeInterval = (4)\b`, secs, messages, `With no answer in <N> it opens`},
	{"told late", "firmware/lib/core/src/problems.h", `kLateAfterS = ([^;]+);`, secs, notifications, `if that was over <N> ago`},
	{"problem checks", "firmware/src/problem_watch.cpp", `kCheckEvery = ([^;]+);`, secs, notifications, `The hub checks them every <N>,`},
	{"silent devices", core + "problem_catalog.cpp", `in\.v\.\*at; \}, ([^,]+),`, secs, notifications, `\| Not heard for <N> \|`},
	{"history on the hub", core + "sample.h", `kHistoryCapacity = ([^;]+);`, mins, architecture, `\| History, <N> \|`},
	{"history on the server", "server/src/copies.ts", `KEEP_HISTORY_MIN = ([^;]+);`, mins, architecture, `\| History, 8 to <N> \|`},
	{"logs on the server", "server/src/copies.ts", `KEEP_LOGS_S = ([^;]+);`, secs, architecture, "`logs`, for <N> \\|"},
}

// The notifications with a threshold: `add("KEY" … threshold(value, below, FROM, CLEAR, HOLD, …`.
var threshold = regexp.MustCompile(`threshold\(\w+, \w+, ([^,]+), ([^,]+), ([^,]+),`)
var entry = regexp.MustCompile(`(?s)\badd\("([\w-]+)"(.*?)N::(\w+),(.*?)\n    (?:add|Text|auto|//|bool)`)

func checkFacts(files map[string]string) []string {
	c := checker{files: files}
	c.facts()
	sort.Strings(c.found)
	return c.found
}

func (c *checker) facts() {
	for _, f := range facts {
		m := regexp.MustCompile(f.code).FindStringSubmatch(c.files[f.file])
		if m == nil {
			c.add("scripts/docs/facts.go", "%s: not found in %s any more", f.what, f.file)
			continue
		}
		want, ok := value(m[1])
		if !ok {
			c.add("scripts/docs/facts.go", "%s: can't read %q in %s", f.what, m[1], f.file)
			continue
		}
		c.stated(f, want*f.unit)
	}
	c.catalogue()
}

// stated: everywhere a fact is said, it's `want`; and the doc that has to say it does.
func (c *checker) stated(f fact, want float64) {
	says := regexp.MustCompile(strings.Replace(f.says, "<N>", number, 1))
	found := false
	for name, text := range c.files {
		if (f.doc != "" && name != f.doc) || strings.HasPrefix(name, "scripts/docs/") || !isText(name) {
			continue
		}
		for _, m := range says.FindAllStringSubmatch(wrapped.ReplaceAllString(text, " "), -1) {
			found = true
			if got, ok := value(m[1]); !ok || !near(got, want) {
				c.add(name, "says %q for the %s; %s has another value", m[1], f.what, f.file)
			}
		}
	}
	if !found && f.doc != "" {
		c.add(f.doc, "no longer says the %s where scripts/docs/facts.go looks (%s)", f.what, f.says)
	}
}

// catalogue: each notification's level, threshold, wait and clearing are as the hub has them.
func (c *checker) catalogue() {
	const file = core + "problem_catalog.cpp"
	code := c.files[file] + "\n    //"
	constants := c.files[core+"readings.h"]
	resolve := func(s string) (float64, bool) {
		s = strings.TrimSuffix(s, " - 1") // "above 1,999" is said "at 2,000"
		if name, ok := strings.CutPrefix(s, "readings::"); ok {
			if m := regexp.MustCompile(name + ` = (\d+)`).FindStringSubmatch(constants); m != nil {
				s = m[1]
			}
		}
		return value(s)
	}
	for rest := code; ; {
		at := entry.FindStringSubmatchIndex(rest)
		if at == nil {
			return
		}
		key, level, body := rest[at[2]:at[3]], rest[at[6]:at[7]], rest[at[8]:at[9]]
		rest = rest[at[9]:]
		var row string
		for _, l := range strings.Split(c.files[notifications], "\n") {
			if strings.HasPrefix(l, "|") && strings.Contains(strings.SplitN(l+"||", "|", 3)[1], "`"+key+"`") {
				row = l
			}
		}
		cells := strings.Split(row, "|")
		if len(cells) < 6 {
			continue // undescribed: coverage says so
		}
		if letters(cells[3]) != letters(level) {
			c.add(notifications, "says %q for the level of `%s`; the hub has %s", strings.TrimSpace(cells[3]), key, level)
		}
		m := threshold.FindStringSubmatch(body)
		if m == nil {
			continue
		}
		said := append(regexp.MustCompile(number).FindAllString(cells[2], 2), regexp.MustCompile(number).FindString(cells[4]))
		if len(said) != 3 {
			c.add(notifications, "`%s`: say its threshold, how long, and when it clears", key)
			continue
		}
		for i, code := range []string{m[1], m[3], m[2]} {
			want, ok := resolve(code)
			if got, read := value(said[i]); !ok || !read || !near(got, want) {
				c.add(notifications, "says %q for `%s`; the hub has %s", strings.TrimSpace(said[i]), key, code)
			}
		}
	}
}

func letters(s string) string {
	return strings.ToLower(regexp.MustCompile(`[^A-Za-z]`).ReplaceAllString(s, ""))
}

func near(a, b float64) bool { return a-b < 0.001 && b-a < 0.001 }

var units = map[string]float64{
	"s": 1, "min": 60, "h": 3600, "day": 86400, "days": 86400, "minute": 60, "two": 2,
	"kSecond": 1, "kMinute": 60, "kHour": 3600, "kDay": 86400,
}
var term = regexp.MustCompile(`^(\d[\d.]*)?\s*([A-Za-z]+)?$`)

// value reads "2 min 10 s", "2 * kMinute + 10 * kSecond", "14 * 24 * 3600", "15'000", "2,000", "two".
func value(s string) (float64, bool) {
	s = regexp.MustCompile(`(\d)[',_](\d)`).ReplaceAllString(strings.TrimSpace(s), "$1$2")
	s = strings.ReplaceAll(strings.ReplaceAll(strings.TrimRight(s, ".,"), " ", " "), "hub::", "")
	s = regexp.MustCompile(`([a-z]) (\d)`).ReplaceAllString(s, "$1 + $2") // "2 min 10 s"
	sum := 0.0
	for _, part := range strings.Split(s, "+") {
		product := 1.0
		for _, t := range strings.Split(part, "*") {
			m := term.FindStringSubmatch(strings.TrimSpace(t))
			if m == nil || m[0] == "" {
				return 0, false
			}
			if m[1] != "" {
				n, err := strconv.ParseFloat(m[1], 64)
				if err != nil {
					return 0, false
				}
				product *= n
			}
			if m[2] != "" {
				u, ok := units[m[2]]
				if !ok {
					return 0, false
				}
				product *= u
			}
		}
		sum += product
	}
	return sum, true
}
