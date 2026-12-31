// Command crash turns the hub's latest crash report into source lines (docs/HUB.md, "Seeing what happened").
//
//	go run ./logs -since 14d -src hub | go run ./crash
//	task crash
//
// The hub logs each crash report as "crash report: <reason> in <task> at <pc> (...), firmware <fingerprint>"
// and "crash report calls: <addresses>". The fingerprint is the start of the crashed firmware's ELF SHA-256;
// `task hub:deploy` archives each installed build in firmware/builds/ under it.
package main

import (
	"bufio"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
)

var (
	headRe  = regexp.MustCompile(`crash report: (.*) at (0x[0-9a-f]+) .*firmware ([0-9a-f]+)`)
	callsRe = regexp.MustCompile(`crash report calls(?: \(stack damaged\))?: (.*)`)
	addrRe  = regexp.MustCompile(`0x[0-9a-f]{8}`)
)

func main() {
	var head, pc, firmware, when string
	var calls []string
	sc := bufio.NewScanner(os.Stdin)
	for sc.Scan() {
		l := sc.Text()
		if m := headRe.FindStringSubmatch(l); m != nil { // a newer report replaces an older one
			head, pc, firmware, calls = m[1], m[2], m[3], nil
			if len(l) > 21 { // "Thu Dec 31 12:42:36  ", as scripts/logs prints it
				when = strings.TrimSpace(l[:21])
			}
		} else if m := callsRe.FindStringSubmatch(l); m != nil && head != "" {
			calls = append(calls, addrRe.FindAllString(m[1], -1)...)
		}
	}
	if head == "" {
		fail("no crash report in the logs given")
	}
	fmt.Printf("%s  %s\nfirmware %s\n\n", when, head, firmware)

	root, _ := filepath.Abs("..")
	elves, _ := filepath.Glob(filepath.Join(root, "firmware", "builds", firmware+"*.elf"))
	if len(elves) != 1 {
		fail("no archived build for firmware %s in firmware/builds/ (found %d)", firmware, len(elves))
	}
	home, _ := os.UserHomeDir()
	tool := filepath.Join(home, ".platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-addr2line")
	out, err := exec.Command(tool, append([]string{"-pfiaC", "-e", elves[0], pc}, calls...)...).CombinedOutput()
	if err != nil {
		fail("addr2line: %v\n%s", err, out)
	}
	root += string(filepath.Separator)
	for i, l := range strings.Split(strings.TrimSpace(string(out)), "\n") {
		l = strings.ReplaceAll(l, root, "")
		if i == 0 {
			fmt.Println("crashed at", l)
		} else {
			fmt.Println("  ", l)
		}
	}
}

func fail(f string, a ...any) {
	fmt.Fprintf(os.Stderr, "crash: "+f+"\n", a...)
	os.Exit(1)
}
