// Command docs checks that the docs still match the code: links, headings, file names and tasks they mention exist, and
// every message field, endpoint, setting, notification, server table, hub task and key is described, and the numbers in
// facts.go are the code's. It can't tell whether a sentence is true.
//
//	task docs:check
package main

import (
	"fmt"
	"os"
	"os/exec"
	"path"
	"regexp"
	"sort"
	"strings"
)

func main() {
	root, err := exec.Command("git", "rev-parse", "--show-toplevel").Output()
	fail(err)
	fail(os.Chdir(strings.TrimSpace(string(root))))
	out, err := exec.Command("git", "ls-files", "-co", "--exclude-standard").Output()
	fail(err)
	files := map[string]string{}
	for _, f := range strings.Fields(string(out)) {
		if b, err := os.ReadFile(f); err == nil {
			files[f] = string(b)
		}
	}
	problems := check(files, func(p string) bool { return exec.Command("git", "check-ignore", "-q", p).Run() == nil })
	problems = append(problems, checkFacts(files)...)
	for _, p := range problems {
		fmt.Println(p)
	}
	if len(problems) > 0 {
		fmt.Printf("%d problems. Fix the doc, or the code if the doc is right.\n", len(problems))
		os.Exit(1)
	}
	fmt.Println("docs: ok")
}

func fail(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "docs:", err)
		os.Exit(1)
	}
}

const messages, notifications = "docs/MESSAGES.md", "docs/NOTIFICATIONS.md"
const architecture, hubDoc = "docs/ARCHITECTURE.md", "docs/HUB.md"

// check returns what's wrong. ignored: whether git ignores a path (secrets and builds, which docs may name).
func check(files map[string]string, ignored func(string) bool) []string {
	c := checker{files: files, ignored: ignored, names: map[string]bool{}, headings: map[string][]string{}}
	for f, s := range files {
		c.names[path.Base(f)] = true
		if strings.HasSuffix(f, ".md") {
			c.headings[f] = headingsOf(s)
		}
	}
	for f, s := range files {
		if strings.HasPrefix(f, "scripts/docs/") || !isText(f) {
			continue
		}
		if strings.HasSuffix(f, ".md") {
			c.links(f, s)
			c.code(f, s)
		} else if f != ".gitignore" && !strings.HasPrefix(f, ".claude/") && strings.Contains(s, "docs/internal") {
			c.add(f, "points at docs/internal, which only the owner has")
		}
		c.pointers(f, s)
	}
	c.coverage()
	sort.Strings(c.found)
	return c.found
}

type checker struct {
	files    map[string]string
	ignored  func(string) bool
	names    map[string]bool     // base names of the files there are
	headings map[string][]string // of each .md
	found    []string
}

func (c *checker) add(file, format string, a ...any) {
	c.found = append(c.found, file+": "+fmt.Sprintf(format, a...))
}

func isText(f string) bool {
	switch path.Ext(f) {
	case ".md", ".h", ".cpp", ".c", ".swift", ".ts", ".go", ".py", ".sh", ".yml", ".ini", ".json", ".jsonc", "":
		return !strings.Contains(f, "/fonts/")
	}
	return false
}

var fence = regexp.MustCompile("(?s)```.*?```")
var heading = regexp.MustCompile(`(?m)^#{1,6} (.+)$`)

func headingsOf(md string) []string {
	var out []string
	for _, m := range heading.FindAllStringSubmatch(fence.ReplaceAllString(md, ""), -1) {
		out = append(out, strings.TrimSpace(m[1]))
	}
	return out
}

func slug(h string) string {
	h = regexp.MustCompile(`[^\p{L}\p{N} _-]`).ReplaceAllString(strings.ToLower(h), "")
	return strings.ReplaceAll(h, " ", "-")
}

func (c *checker) exists(p string) bool {
	p = strings.TrimSuffix(p, "/")
	if _, ok := c.files[p]; ok {
		return true
	}
	for f := range c.files {
		if strings.HasPrefix(f, p+"/") {
			return true
		}
	}
	return c.ignored(p) || c.ignored(p+"/") // "docs/internal/" is ignored only as a folder
}

var link = regexp.MustCompile(`\]\(([^)\s]+)\)`)

// links: the file and the heading a relative link names.
func (c *checker) links(f, s string) {
	for _, m := range link.FindAllStringSubmatch(fence.ReplaceAllString(s, ""), -1) {
		if strings.Contains(m[1], "://") || strings.HasPrefix(m[1], "mailto:") {
			continue
		}
		file, anchor, _ := strings.Cut(m[1], "#")
		target := f
		if file != "" {
			target = path.Join(path.Dir(f), file)
		}
		if !c.exists(target) {
			c.add(f, "link to %s, which doesn't exist", m[1])
			continue
		}
		ok := anchor == ""
		for _, h := range c.headings[target] {
			ok = ok || slug(h) == anchor
		}
		if !ok {
			c.add(f, "link to %s: no such heading", m[1])
		}
	}
}

var span = regexp.MustCompile("`([^`\n]+)`")
var pathLike = regexp.MustCompile(`^[\w.-]+(/[\w.-]+)+/?$`)
var fileLike = regexp.MustCompile(`^[\w-]+\.(h|cpp|swift|ts|go|py|sh|md|json|ini|yml)$`)
var taskCall = regexp.MustCompile(`(?:^|&& )task ([a-z]+(?::[a-z-]+)*)`)
var taskDef = regexp.MustCompile(`(?m)^  ([a-z]+(?::[a-z-]+)*):`)

// code: the paths, file names and tasks in backticks.
func (c *checker) code(f, s string) {
	tasks := map[string]bool{}
	for _, m := range taskDef.FindAllStringSubmatch(c.files["Taskfile.yml"], -1) {
		tasks[m[1]] = true
	}
	for _, m := range span.FindAllStringSubmatch(fence.ReplaceAllString(s, ""), -1) {
		t := m[1]
		if pathLike.MatchString(t) {
			first, _, _ := strings.Cut(t, "/")
			switch {
			case c.exists(t) || c.exists("firmware/"+t) || c.exists(path.Join(path.Dir(f), t)):
			case c.exists(first) || c.exists("firmware/"+first):
				c.add(f, "names %s, which doesn't exist", t)
			}
		} else if fileLike.MatchString(t) && !c.names[t] && !c.ignored(t) {
			c.add(f, "names %s, which doesn't exist", t)
		}
		for _, m := range taskCall.FindAllStringSubmatch(t, -1) {
			if !tasks[m[1]] {
				c.add(f, "names `task %s`, which doesn't exist", m[1])
			}
		}
	}
}

var wrapped = regexp.MustCompile(`\n\s*(?:///?|#|;|--)?\s*`)
var pointer = regexp.MustCompile(`docs/([A-Z][A-Z-]*)\.md((?:(?:,| and) "[^"]+")*)`)
var quoted = regexp.MustCompile(`"([^"]+)"`)
var numbered = regexp.MustCompile(`\.md,? (§ ?)?\d+(\.\d+)?\b`)

// pointers: `docs/HUB.md, "Roof fan"` in a comment or a doc names a real doc and heading.
func (c *checker) pointers(f, s string) {
	s = wrapped.ReplaceAllString(s, " ")
	for _, m := range pointer.FindAllStringSubmatch(s, -1) {
		doc := "docs/" + m[1] + ".md"
		if !c.exists(doc) {
			c.add(f, "points at %s, which doesn't exist", doc)
			continue
		}
		for _, h := range quoted.FindAllStringSubmatch(m[2], -1) {
			ok := false
			for _, have := range c.headings[doc] {
				ok = ok || have == h[1]
			}
			if !ok {
				c.add(f, "points at %s, %q: no such heading", doc, h[1])
			}
		}
	}
	if m := numbered.FindString(s); m != "" || strings.Contains(s, ".md §") {
		c.add(f, "points at a doc by section number; use the heading's words")
	}
}

// all returns every first group of re in the files named.
func (c *checker) all(re string, files ...string) []string {
	seen := map[string]bool{}
	var out []string
	for _, f := range files {
		if _, ok := c.files[f]; !ok {
			c.add("scripts/docs/main.go", "reads %s, which doesn't exist", f)
		}
		for _, m := range regexp.MustCompile(re).FindAllStringSubmatch(c.files[f], -1) {
			if !seen[m[1]] {
				seen[m[1]] = true
				out = append(out, m[1])
			}
		}
	}
	return out
}

// described: each of `names` is in the doc, in backticks.
func (c *checker) described(doc, what string, names []string) {
	have := map[string]bool{}
	for _, m := range span.FindAllStringSubmatch(fence.ReplaceAllString(c.files[doc], ""), -1) {
		have[strings.TrimLeft(m[1], "GETPOSU ")] = true // "GET /logs"
		have[m[1]] = true
	}
	for _, n := range names {
		if !have[n] {
			c.add(doc, "doesn't describe the %s `%s`", what, n)
		}
	}
	if len(names) == 0 {
		c.add("scripts/docs/main.go", "found no %ss: the code it reads has changed shape", what)
	}
}

// coverage: what the code sends is described, and what's described is still in the code.
func (c *checker) coverage() {
	c.described(messages, "message", c.all(`\bt: "(\w+)"`, "server/src/protocol.ts"))
	c.described(messages, "field", c.all(`\w\["(\w+)"\]`, "firmware/src/messages.cpp", core+"fan_messages.cpp"))
	c.described(messages, "weather field", c.all(`\bm\["(\w+)"\]`, core+"forecast.cpp"))
	c.described(messages, "Bluetooth message", c.all(`\bt == "(\w+)"`, core+"link_session.cpp"))
	c.described(messages, "command field", c.all(`read\(o, "(\w+)"`, core+"fan_messages.cpp"))
	c.described(messages, "setting", c.all(`\bd\["(\w+)"\]`, core+"hub_settings.cpp"))
	endpoints := c.all(`"(/[a-z/]+)"`, "server/src/index.ts")
	c.described(messages, "endpoint", endpoints)
	keys := c.all(`\badd\("([\w-]+)"`, core+"problem_catalog.cpp")
	c.described(notifications, "notification", keys)
	c.described(architecture, "server table", c.all(`CREATE TABLE IF NOT EXISTS (\w+)`, "server/src/van.ts"))
	var src []string
	for f := range c.files {
		if strings.HasPrefix(f, "firmware/src/") && strings.HasSuffix(f, ".cpp") {
			src = append(src, f)
		}
	}
	c.described(hubDoc, "hub task", c.all(`xTaskCreate\w*\(\s*\w+,\s*"(\w+)"`, src...))
	const key = `[A-Z]+_(?:TOKEN|SECRET|PASSWORD)`
	secrets := c.all(`(?m)^#define (`+key+`)\b`, "firmware/include/secrets.example.h")
	secrets = append(secrets, c.all(`\benv\.(`+key+`)\b`, "server/src/index.ts")...)
	c.described(architecture, "key", secrets)

	gone := func(doc, what string, documented, real []string) {
		for _, d := range documented {
			ok := false
			for _, r := range real {
				ok = ok || r == d
			}
			if !ok {
				c.add(doc, "describes the %s `%s`, which isn't in the code", what, d)
			}
		}
	}
	gone(architecture, "key", c.all("(?m)^\\| `("+key+")` \\|", architecture), secrets)
	gone(messages, "endpoint", c.all("(?m)^\\| `(?:GET|POST|PUT) (/[a-z/]+)`", messages), endpoints)
	var listed []string
	for _, row := range c.all("(?m)^\\| (`[^|]+`) \\|", notifications) {
		for _, m := range span.FindAllStringSubmatch(row, -1) {
			listed = append(listed, m[1])
		}
	}
	gone(notifications, "notification", listed, keys)

	// The fields in the snapshot, health, settings and command tables appear in the firmware's strings; the van's, which
	// the hub has no part in, in the server's code.
	var hub, server strings.Builder
	for f, s := range c.files {
		if strings.HasPrefix(f, "firmware/src/") || strings.HasPrefix(f, "firmware/lib/") {
			hub.WriteString(s)
		}
		if strings.HasPrefix(f, "server/src/") {
			server.WriteString(s)
		}
	}
	_, tables, _ := strings.Cut(c.files[messages], "\n## Snapshot\n")
	tables, van, _ := strings.Cut(tables, "\n## The van\n")
	word := regexp.MustCompile(`^[a-z]\w*$`)
	for _, m := range span.FindAllStringSubmatch(tables, -1) {
		if word.MatchString(m[1]) && !strings.Contains(hub.String(), `"`+m[1]+`"`) {
			c.add(messages, "describes `%s`, which isn't in the hub's code", m[1])
		}
	}
	for _, m := range span.FindAllStringSubmatch(van, -1) {
		if word.MatchString(m[1]) && !regexp.MustCompile(`"`+m[1]+`"|\b`+m[1]+`\??: `).MatchString(server.String()) {
			c.add(messages, "describes `%s`, which isn't in the server's code", m[1])
		}
	}

	for f := range c.files {
		mine := f == "README.md" || f == "CLAUDE.md" || strings.HasPrefix(f, ".claude/") // the last two: rules, not docs
		if path.Ext(f) == ".md" && !mine && !strings.Contains(c.files["README.md"], "("+f) {
			c.add("README.md", "doesn't list %s", f)
		}
	}
}
