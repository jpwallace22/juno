package main

// The fan's board over Bluetooth, from this Mac: what the hub will do (firmware/lib/fanlink, fan-board/).

import (
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"os"
	"regexp"
	"strconv"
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
		dev.Disconnect()
		return nil, fmt.Errorf("fan service not found: %v", err)
	}
	chars, err := svcs[0].DiscoverCharacteristics([]bluetooth.UUID{fanAsk, fanTell})
	if err != nil || len(chars) != 2 {
		dev.Disconnect()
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
			dev.Disconnect()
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
	defer l.dev.Disconnect()
	if err := l.signIn(); err != nil {
		return err
	}
	switch {
	case args[0] == "update":
		return l.update(func(r fanReport) bool { return r.wifi }, "on the van Wi-Fi, ready for an update")
	case args[0] == "proven":
		return l.update(func(r fanReport) bool { return !r.trial }, "the new version can be updated again: it stays")
	case args[0] == "timing" && len(args) == 5:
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
	return fmt.Errorf("fan [press <button> [n] | update | proven | timing <tap> <power> <hold> <gap> | stranger]")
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

// press sends each press as soon as the last is reported done, as the hub does.
func (l *fanLink) press(button byte, count int) error {
	number, start := l.last.lastPress, time.Now()
	for i := 0; i < count; i++ {
		number++
		a, err := l.say(fanPress(number, button))
		if err != nil {
			return err
		}
		if a != "ok" {
			return fmt.Errorf("press %d: %s", number, a)
		}
		late := time.After(8 * time.Second)
		for done := false; !done; {
			select {
			case r := <-l.reports:
				done = r.lastPress == number
			case <-late:
				return fmt.Errorf("press %d: never reported done", number)
			}
		}
	}
	total := time.Since(start)
	fmt.Printf("%d presses done in %.2f s (%.0f ms each)\n", count, total.Seconds(), float64(total.Milliseconds())/float64(count))
	a, err := l.say(fanPress(number, button))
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
		l.dev.Disconnect()
	}
	return nil
}
