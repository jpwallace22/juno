package main

// The fan's board over Bluetooth, from this Mac: what the hub will do (firmware/lib/fanlink, fan-board/).

import (
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"math"
	"os"
	"regexp"
	"strconv"
	"strings"
	"time"

	"tinygo.org/x/bluetooth"
)

var (
	fanService = mustUUID("7b2d0010-0e1d-4586-9787-30944a426a07")
	fanAsk     = mustUUID("7b2d0011-0e1d-4586-9787-30944a426a07")
	fanTell    = mustUUID("7b2d0012-0e1d-4586-9787-30944a426a07")

	fanButtons = map[string]byte{"power": 1, "faster": 2, "slower": 3, "direction": 4, "auto": 5, "hold": 6, "lid": 7}
	fanResults = []string{"ok", "already done", "busy", "refused", "sign in first", "wrong secret", "unreadable"}
)

type fanReport struct {
	millivolts uint16
	shunt      int16
	boot       uint32
	lastPress  uint32
	autoLight  bool
	powerCut   bool
	sensor     bool
	wifi       bool
	trial      bool
}

func (r fanReport) String() string {
	return fmt.Sprintf("%.2f V, shunt %.1f uV, last press %d, auto light %v, boot %08x (power cut %v), sensor %v, wifi %v, on trial %v",
		float64(r.millivolts)/1000, float64(r.shunt)*2.5, r.lastPress, r.autoLight, r.boot, r.powerCut, r.sensor, r.wifi, r.trial)
}

func parseFanReport(d []byte) fanReport {
	le := binary.LittleEndian
	return fanReport{le.Uint16(d), int16(le.Uint16(d[2:])), le.Uint32(d[4:]), le.Uint32(d[8:]), d[12]&1 != 0, d[12]&2 != 0, d[12]&4 != 0, d[12]&8 != 0, d[12]&16 != 0}
}

func parseFanBroadcast(company uint16, d []byte) (fanReport, bool) {
	if company != 0xFFFF || len(d) != 16 || string(d[:3]) != "JF\x01" {
		return fanReport{}, false
	}
	return parseFanReport(d[3:]), true
}

func parseFanTell(d []byte) (r *fanReport, result byte, number uint32, ok bool) {
	switch {
	case len(d) == 14 && d[0] == 1:
		v := parseFanReport(d[1:])
		return &v, 0, 0, true
	case len(d) == 6 && d[0] == 2 && int(d[1]) < len(fanResults):
		return nil, d[1], binary.LittleEndian.Uint32(d[2:]), true
	}
	return nil, 0, 0, false
}

func fanPress(number uint32, button byte) []byte {
	return append(binary.LittleEndian.AppendUint32([]byte{2}, number), button)
}

// fanTiming: tap, power, hold, gap, then faster and slower's own hold and pause (left out: the tap's and the gap).
func fanTiming(ms ...uint16) []byte {
	b := []byte{3}
	for _, v := range ms {
		b = binary.LittleEndian.AppendUint16(b, v)
	}
	return b
}

// fanHello signs in with the secret the hub and board share, from the hub's gitignored secrets.h.
func fanHello() ([]byte, error) {
	src, err := os.ReadFile("../firmware/include/secrets.h")
	if err != nil {
		return nil, err
	}
	m := regexp.MustCompile(`(?m)^#define\s+FAN_SECRET\s+"([0-9a-fA-F]{32})"`).FindSubmatch(src)
	if m == nil {
		return nil, fmt.Errorf("FAN_SECRET is missing from firmware/include/secrets.h")
	}
	key, err := hex.DecodeString(string(m[1]))
	return append([]byte{1}, key...), err
}

type fanLink struct {
	dev     bluetooth.Device
	ask     bluetooth.DeviceCharacteristic
	answers chan byte
	reports chan fanReport
	last    fanReport
}

// findFan listens for the board's broadcast.
func findFan(d time.Duration, each func(fanReport, int16)) (addr *bluetooth.Address, last fanReport, err error) {
	err = scanFor(d, func(r bluetooth.ScanResult) bool {
		for _, m := range r.ManufacturerData() {
			if rep, ok := parseFanBroadcast(m.CompanyID, m.Data); ok {
				a := r.Address
				addr, last = &a, rep
				if each == nil {
					return true
				}
				each(rep, r.RSSI)
			}
		}
		return false
	})
	if err == nil && addr == nil {
		err = fmt.Errorf("the fan's board isn't heard")
	}
	return
}

func openFan() (*fanLink, error) {
	addr, last, err := findFan(15*time.Second, nil)
	if err != nil {
		return nil, err
	}
	start := time.Now()
	dev, err := adapter.Connect(*addr, bluetooth.ConnectionParams{ConnectionTimeout: bluetooth.NewDuration(10 * time.Second)})
	if err != nil {
		return nil, fmt.Errorf("connect: %w", err)
	}
	l := &fanLink{dev: dev, answers: make(chan byte, 16), reports: make(chan fanReport, 256), last: last}
	svcs, err := dev.DiscoverServices([]bluetooth.UUID{fanService})
	if err != nil || len(svcs) == 0 {
		_ = dev.Disconnect()
		return nil, fmt.Errorf("fan service not found: %v", err)
	}
	chars, err := svcs[0].DiscoverCharacteristics([]bluetooth.UUID{fanAsk, fanTell})
	if err != nil || len(chars) != 2 {
		_ = dev.Disconnect()
		return nil, fmt.Errorf("fan characteristics not found: %v", err)
	}
	for _, c := range chars {
		if c.UUID() == fanAsk {
			l.ask = c
			continue
		}
		if err := c.EnableNotifications(func(d []byte) {
			if r, result, _, ok := parseFanTell(d); !ok {
				fmt.Printf("  unreadable: %s\n", hexs(d))
			} else if r != nil {
				l.reports <- *r
			} else {
				l.answers <- result
			}
		}); err != nil {
			_ = dev.Disconnect()
			return nil, fmt.Errorf("listen: %w", err)
		}
	}
	fmt.Printf("connected in %d ms\n", time.Since(start).Milliseconds())
	return l, nil
}

// say sends one ask and gives the board's answer.
func (l *fanLink) say(b []byte) (string, error) {
	if _, err := l.ask.Write(b); err != nil {
		return "", err
	}
	select {
	case a := <-l.answers:
		return fanResults[a], nil
	case <-time.After(3 * time.Second):
		return "", fmt.Errorf("no answer")
	}
}

func (l *fanLink) signIn() error {
	hello, err := fanHello()
	if err != nil {
		return err
	}
	if a, err := l.say(hello); err != nil || a != "ok" {
		return fmt.Errorf("sign in: %s %v", a, err)
	}
	return nil
}

func runFan(d time.Duration, args []string) error {
	if len(args) == 0 {
		n, start := 0, time.Now()
		var prev fanReport
		_, _, err := findFan(d, func(r fanReport, rssi int16) {
			if n++; n == 1 || r.lastPress != prev.lastPress || r.autoLight != prev.autoLight || r.wifi != prev.wifi || r.trial != prev.trial || r.boot != prev.boot {
				fmt.Printf("%5.1f s  %d dBm  %v\n", time.Since(start).Seconds(), rssi, r)
			}
			prev = r
		})
		fmt.Printf("%d broadcasts in %.0f s\n", n, time.Since(start).Seconds())
		return err
	}
	var times []fanTimes
	var presses int
	if args[0] == "times" { // checked before connecting
		var err error
		if times, presses, err = parseFanTimes(args[1:]); err != nil {
			return err
		}
	}
	if args[0] == "stranger" {
		return fanStranger()
	}
	if args[0] == "proven" {
		if err := waitForTrial(40 * time.Second); err != nil {
			return err
		}
	}
	l, err := openFan()
	if err != nil {
		return err
	}
	defer func() { _ = l.dev.Disconnect() }()
	if err := l.signIn(); err != nil {
		return err
	}
	switch {
	case args[0] == "update":
		return l.update(func(r fanReport) bool { return r.wifi }, "on the van Wi-Fi, ready for an update")
	case args[0] == "proven":
		return l.update(func(r fanReport) bool { return !r.trial }, "the new version can be updated again: it stays")
	case args[0] == "timing" && (len(args) == 5 || len(args) == 7):
		var ms []uint16
		for _, a := range args[1:] {
			v, err := strconv.ParseUint(a, 10, 16)
			if err != nil {
				return err
			}
			ms = append(ms, uint16(v))
		}
		a, err := l.say(fanTiming(ms...))
		fmt.Println("timing:", a)
		return err
	case args[0] == "do" && len(args) >= 2:
		return l.do(args[1:])
	case args[0] == "times" && len(args) >= 2:
		return l.times(times, presses)
	case args[0] == "press" && len(args) >= 2:
		button, ok := fanButtons[args[1]]
		if !ok {
			return fmt.Errorf("no such button: %s", args[1])
		}
		count := 1
		if len(args) > 2 {
			count, _ = strconv.Atoi(args[2])
		}
		return l.press(button, count)
	}
	return fmt.Errorf("fan [press <button> [n] | do <button|seconds>... | times <hold>/<pause>... [presses] | update | proven | timing <tap> <power> <hold> <gap> [<step> <step gap>] | stranger]")
}

// waitForTrial waits to hear the board running a new version.
func waitForTrial(d time.Duration) error {
	for end := time.Now().Add(d); time.Now().Before(end); {
		if _, r, err := findFan(3*time.Second, nil); err == nil && r.trial {
			return nil
		}
		time.Sleep(300 * time.Millisecond)
	}
	return fmt.Errorf("the board isn't running a new version on trial: did the update go in?")
}

// update asks for the board's Wi-Fi, then waits until its reports say what's wanted.
func (l *fanLink) update(wanted func(fanReport) bool, then string) error {
	start := time.Now()
	if a, err := l.say([]byte{4}); err != nil || a != "ok" {
		return fmt.Errorf("asking for an update: %s %v", a, err)
	}
	late := time.After(90 * time.Second)
	for {
		select {
		case r := <-l.reports:
			if wanted(r) {
				fmt.Printf("%s (%.0f s)\n", then, time.Since(start).Seconds())
				return nil
			}
		case <-late:
			return fmt.Errorf("gave up after 90 s: is Space Beam on?")
		}
	}
}

// do presses each button as soon as the board has done the last, waiting where a number of seconds is given,
// and prints every report: what the fan draws meanwhile.
func (l *fanLink) do(steps []string) error {
	number, start := l.last.lastPress, time.Now()
	show := func(r fanReport) {
		light := ""
		if r.autoLight {
			light = "  auto light"
		}
		fmt.Printf("%5.1f s  %6.3f A  press %d%s\n", time.Since(start).Seconds(), float64(r.shunt)*2.5e-6/0.010, r.lastPress, light)
	}
	for _, step := range steps {
		if wait, err := strconv.ParseFloat(step, 64); err == nil {
			for end := time.After(time.Duration(wait * float64(time.Second))); end != nil; {
				select {
				case r := <-l.reports:
					show(r)
				case <-end:
					end = nil
				}
			}
			continue
		}
		button, ok := fanButtons[step]
		if !ok {
			return fmt.Errorf("no such button: %s", step)
		}
		number++
		fmt.Printf("%5.1f s  -- %s (press %d)\n", time.Since(start).Seconds(), step, number)
		if a, err := l.say(fanPress(number, button)); err != nil || a != "ok" {
			return fmt.Errorf("%s: %s %v", step, a, err)
		}
		for late, done := time.After(8*time.Second), false; !done; {
			select {
			case r := <-l.reports:
				show(r)
				done = r.lastPress == number
			case <-late:
				return fmt.Errorf("%s: never reported done", step)
			}
		}
	}
	return nil
}

// The real fan's watts at each speed, lid open and air out (measured 2026-12-23), with the battery at about 12.8 V.
var fanWatts = []float64{0, 2, 3.6, 6.3, 11, 16, 19, 23, 31, 40, 50}

// watts is what the fan draws, as it would at 12.8 V: charging (14 V), speed 9 draws nearly what 10 does otherwise.
func (r fanReport) watts() float64 {
	volts := float64(r.millivolts) / 1000
	if volts == 0 {
		return 0
	}
	amps := float64(r.shunt) * 2.5e-6 / 0.010
	return volts * amps * (12.8 / volts) * (12.8 / volts)
}

// fanSpeed is the speed that draws nearest to w.
func fanSpeed(w float64) int {
	best := 0
	for s := range fanWatts {
		if math.Abs(fanWatts[s]-w) < math.Abs(fanWatts[best]-w) {
			best = s
		}
	}
	return best
}

// speed waits for the fan to settle, then tells its speed from two seconds of its power.
func (l *fanLink) speed(settle time.Duration) (int, float64) {
	var sum float64
	n, from, end := 0, time.Now().Add(settle), time.After(settle+2500*time.Millisecond)
	for {
		select {
		case r := <-l.reports:
			l.last = r
			if time.Now().After(from) {
				sum += r.watts()
				n++
			}
		case <-end:
			w := sum / float64(max(n, 1))
			return fanSpeed(w), w
		}
	}
}

// fanTimes: how long faster and slower are held, and the pause after, in ms.
type fanTimes struct{ held, pause uint16 }

func (t fanTimes) String() string { return fmt.Sprintf("held %d, pause %d", t.held, t.pause) }

// The slowest, known to work: to get back to a speed after a miss, and what the board is left with.
var fanSafe = fanTimes{150, 300}

const fanRun = 6 // presses from speed 3 to 9, or back

// parseFanTimes reads "150/100 120/100 36": the times to try, then the presses at each (36 if not given),
// rounded up to whole runs there and back.
func parseFanTimes(args []string) (list []fanTimes, presses int, err error) {
	presses = 36
	for i, a := range args {
		held, pause, pair := strings.Cut(a, "/")
		if !pair {
			n, err := strconv.Atoi(a)
			if err != nil || n < 1 || i != len(args)-1 {
				return nil, 0, fmt.Errorf("times: %q isn't <hold>/<pause>, or a number of presses at the end", a)
			}
			presses = n
			continue
		}
		h, err1 := strconv.ParseUint(held, 10, 16)
		p, err2 := strconv.ParseUint(pause, 10, 16)
		if err1 != nil || err2 != nil || h == 0 {
			return nil, 0, fmt.Errorf("times: %q isn't <hold>/<pause> in ms", a)
		}
		list = append(list, fanTimes{uint16(h), uint16(p)})
	}
	if len(list) == 0 {
		return nil, 0, fmt.Errorf("times: nothing to try")
	}
	const both = 2 * fanRun
	return list, (presses + both - 1) / both * both, nil
}

// fanFault says what went wrong in a run from one speed to another: nothing, presses missed, or counted twice.
func fanFault(from, want, got int) string {
	short := want - got
	if want < from {
		short = -short
	}
	switch {
	case short > 0:
		return fmt.Sprintf("%d missed", short)
	case short < 0:
		return fmt.Sprintf("%d too many", -short)
	}
	return ""
}

func (l *fanLink) setTimes(t fanTimes) error {
	const tap, power, hold, gap = 150, 750, 3500, 100 // the other buttons', as the hub sets them (firmware/src/roof_fan.cpp)
	if a, err := l.say(fanTiming(tap, power, hold, gap, t.held, t.pause)); err != nil || a != "ok" {
		return fmt.Errorf("timing: %s %v", a, err)
	}
	return nil
}

// times finds how quick presses can be (docs/DEVICES.md, "MaxxFan and its board"): with the fan running at speed 3 (lid open, air
// out), six faster then six slower, over and over, the speed after each six read from its power. Stops at the
// first press missed or counted twice, and leaves the fan at speed 3.
func (l *fanLink) times(list []fanTimes, presses int) (err error) {
	defer func() {
		if e := l.setTimes(fanSafe); e != nil {
			fmt.Println("timing NOT put back (the hub sets it when it connects):", e)
		}
	}()
	at, w := l.speed(time.Second)
	fmt.Printf("start: speed %d (%.1f W)\n", at, w)
	if at != 3 {
		return fmt.Errorf("start it at speed 3 first: lid open, air out")
	}
	for _, t := range list {
		if err := l.setTimes(t); err != nil {
			return err
		}
		var took time.Duration
		for done := 0; done < presses; done += fanRun {
			button, want, settle := fanButtons["faster"], 9, 3*time.Second
			if at == 9 {
				button, want, settle = fanButtons["slower"], 3, 5*time.Second
			}
			d, err := l.presses(button, fanRun)
			if err != nil {
				return err
			}
			took += d
			got, w := l.speed(settle)
			fmt.Printf("  %v: %3d of %d, speed %d to %d (%.1f W), %d ms each\n", t, done+fanRun, presses, at, got, w,
				d.Milliseconds()/fanRun)
			if fault := fanFault(at, want, got); fault != "" {
				fmt.Printf("%v: FAILED, %s in presses %d to %d\n", t, fault, done+1, done+fanRun)
				return l.back(got)
			}
			at = got
		}
		fmt.Printf("%v: %d presses, none missed or counted twice, %d ms each\n", t, presses, int(took.Milliseconds())/presses)
	}
	return nil
}

// back steps to speed 3 one slow press at a time, after a fault.
func (l *fanLink) back(at int) error {
	if err := l.setTimes(fanSafe); err != nil {
		return err
	}
	for tries := 0; at != 3 && tries < 12; tries++ {
		button := fanButtons["faster"]
		if at > 3 {
			button = fanButtons["slower"]
		}
		if _, err := l.presses(button, 1); err != nil {
			return err
		}
		at, _ = l.speed(4 * time.Second)
	}
	if at != 3 {
		return fmt.Errorf("couldn't get back to speed 3: it's at %d", at)
	}
	fmt.Println("back at speed 3")
	return nil
}

// presses keeps the board one press ahead (it takes the next while one is under way), and says how long they took.
func (l *fanLink) presses(button byte, count int) (time.Duration, error) {
	done, start := l.last.lastPress, time.Now()
	sent, end := done, done+uint32(count)
	full := false // it has as many as it takes, until one's done
	late := time.After(time.Duration(count)*time.Second + 8*time.Second)
	for done < end {
		if sent < end && !full {
			switch a, err := l.say(fanPress(sent+1, button)); {
			case err != nil:
				return 0, err
			case a == "ok":
				sent++
				full = sent-done >= 2
			case a == "busy":
				full = true
			default:
				return 0, fmt.Errorf("press %d: %s", sent+1, a)
			}
			if !full {
				continue
			}
		}
		select {
		case r := <-l.reports:
			if r.lastPress > done && r.lastPress <= end {
				done, full = r.lastPress, false
				l.last.lastPress = done
			}
		case <-late:
			return 0, fmt.Errorf("press %d: never reported done", done+1)
		}
	}
	return time.Since(start), nil
}

func (l *fanLink) press(button byte, count int) error {
	total, err := l.presses(button, count)
	if err != nil {
		return err
	}
	fmt.Printf("%d presses done in %.2f s (%.0f ms each)\n", count, total.Seconds(), float64(total.Milliseconds())/float64(count))
	a, err := l.say(fanPress(l.last.lastPress, button))
	fmt.Printf("the last one sent again: %s\n", a)
	return err
}

// fanStranger presses without signing in, gives a wrong secret, then holds the line silently: each must be
// hung up on.
func fanStranger() error {
	for _, try := range []string{"no secret", "wrong secret", "silent"} {
		l, err := openFan()
		if err != nil {
			return err
		}
		start := time.Now()
		if try == "wrong secret" {
			a, err := l.say(append([]byte{1}, make([]byte, 16)...))
			fmt.Printf("%s: hello: %s %v\n", try, a, err)
		}
		if try == "no secret" {
			a, err := l.say(fanPress(l.last.lastPress+1, 7))
			fmt.Printf("%s: press: %s %v\n", try, a, err)
		}
		dropped := false
		for time.Since(start) < 9*time.Second && !dropped {
			time.Sleep(100 * time.Millisecond)
			up, err := l.dev.Connected()
			dropped = err != nil || !up
		}
		fmt.Printf("%s: hung up on: %v, after %.1f s\n", try, dropped, time.Since(start).Seconds())
		_ = l.dev.Disconnect()
	}
	return nil
}
