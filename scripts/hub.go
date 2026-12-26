package main

import (
	"bufio"
	"encoding/binary"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"

	"tinygo.org/x/bluetooth"
)

// The hub's Bluetooth service for Juno (docs/MESSAGES.md, "Over Bluetooth").
var (
	hubService = mustUUID("7b2d0001-0e1d-4586-9787-30944a426a07")
	hubRx      = mustUUID("7b2d0002-0e1d-4586-9787-30944a426a07")
	hubTx      = mustUUID("7b2d0003-0e1d-4586-9787-30944a426a07")
	hubGlance  = mustUUID("7b2d0004-0e1d-4586-9787-30944a426a07")
)

func mustUUID(s string) bluetooth.UUID {
	u, err := bluetooth.ParseUUID(s)
	if err != nil {
		panic(err)
	}
	return u
}

// appToken comes from $JUNO_APP_TOKEN, else server/.dev.vars (APP_TOKEN). Never printed.
func appToken() (string, error) {
	if t := os.Getenv("JUNO_APP_TOKEN"); t != "" {
		return t, nil
	}
	f, err := os.Open(filepath.Join("..", "server", ".dev.vars"))
	if err != nil {
		return "", fmt.Errorf("no app token: set JUNO_APP_TOKEN or create server/.dev.vars")
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		if v, ok := strings.CutPrefix(sc.Text(), "APP_TOKEN="); ok {
			return strings.Trim(v, `"`), nil
		}
	}
	return "", fmt.Errorf("APP_TOKEN not in server/.dev.vars")
}

// splitMessage frames a message into chunks: [number, index, count, payload...] (docs/MESSAGES.md, "Over Bluetooth").
func splitMessage(number byte, msg []byte, maxChunk int) [][]byte {
	per := maxChunk - 3
	count := (len(msg) + per - 1) / per
	if count == 0 {
		count = 1
	}
	var out [][]byte
	for i := 0; i < count; i++ {
		end := min((i+1)*per, len(msg))
		c := append([]byte{number, byte(i), byte(count)}, msg[i*per:end]...)
		out = append(out, c)
	}
	return out
}

// joiner reassembles chunks into messages.
type joiner struct {
	active       bool
	number, next byte
	count        byte
	buf          []byte
}

func (j *joiner) add(c []byte) ([]byte, bool) {
	if len(c) < 3 || c[2] == 0 || c[1] >= c[2] {
		j.active = false
		return nil, false
	}
	if c[1] == 0 {
		j.active, j.number, j.count, j.next, j.buf = true, c[0], c[2], 0, nil
	} else if !j.active || c[0] != j.number || c[1] != j.next || c[2] != j.count {
		j.active = false
		return nil, false
	}
	j.buf = append(j.buf, c[3:]...)
	j.next++
	if j.next < j.count {
		return nil, false
	}
	j.active = false
	return j.buf, true
}

func printGlance(b []byte) {
	if len(b) < 31 {
		fmt.Printf("glance: %d bytes (expected 31): %s\n", len(b), hexs(b))
		return
	}
	u16 := func(at int) uint16 { return binary.LittleEndian.Uint16(b[at:]) }
	age := func(at int) string {
		if a := u16(at); a != 0xFFFF {
			return fmt.Sprintf("%ds ago", a)
		}
		return "unknown"
	}
	fmt.Printf("glance v%d, time %d\n", b[0], binary.LittleEndian.Uint32(b[1:]))
	fmt.Printf("  battery %d%%  %.2f V  %+.1f A  (%s)\n", b[5], float64(u16(6))/100, float64(int16(u16(8)))/10, age(10))
	fmt.Printf("  heater state %d  flags %03b  set %d  room %d  (%s)\n", b[12], b[13], b[14], int8(b[15]), age(16))
	fmt.Printf("  fridge %.1f °F  (%s)\n", float64(int16(u16(18)))/10, age(20))
	fmt.Printf("  propane %d%%  (%s)\n", b[22], age(23))
	fmt.Printf("  solar %d W  (%s)\n", u16(25), age(27))
	fmt.Printf("  battery level %d  hub flags %02b\n", b[29], b[30])
}

// summarize prints one line per message from the hub.
func summarize(raw []byte, start time.Time) {
	var m map[string]any
	if err := json.Unmarshal(raw, &m); err != nil {
		fmt.Printf("%6.1fs  unreadable (%d bytes)\n", time.Since(start).Seconds(), len(raw))
		return
	}
	t, _ := m["t"].(string)
	line := fmt.Sprintf("%6.1fs  %-8s %5d bytes", time.Since(start).Seconds(), t, len(raw))
	switch t {
	case "welcome":
		line += fmt.Sprintf("  fw %v", m["fw"])
	case "snap":
		s, _ := m["s"].(map[string]any)
		if b, ok := s["battery"].(map[string]any); ok {
			line += fmt.Sprintf("  battery %v%%", b["soc"])
		}
		if h, ok := s["heater"].(map[string]any); ok {
			line += fmt.Sprintf("  heater on=%v", h["on"])
		}
		if f, ok := s["fan"].(map[string]any); ok {
			line += fmt.Sprintf("  fan %v lid=%v busy=%v", f["mode"], f["lidOpen"], f["busy"])
		}
		if a, ok := s["air"].(map[string]any); ok {
			line += fmt.Sprintf("  CO2 %v ppm", a["co2"])
		}
		if hl, ok := m["h"].(map[string]any); ok {
			line += fmt.Sprintf("  heap %v KB (low %v)", hl["heapKB"], hl["heapLowKB"])
		}
	default:
		line += "  " + string(raw)
	}
	fmt.Println(line)
}

// runHub connects to the hub's Juno service, reads glance, signs in and prints what arrives. Each of `fan` is
// a roof fan command (docs/MESSAGES.md, "Commands"), sent 5 s apart as Juno sends it: go run . hub '{"mode":"vent"}'
func runHub(d time.Duration, fan []string) error {
	token, err := appToken()
	if err != nil {
		return err
	}
	var addr *bluetooth.Address
	var name string
	fmt.Println("Looking for the hub's Juno service...")
	if err := scanFor(15*time.Second, func(r bluetooth.ScanResult) bool {
		if r.HasServiceUUID(hubService) || strings.HasPrefix(r.LocalName(), "Juno Hub") {
			a := r.Address
			addr, name = &a, r.LocalName()
			return true
		}
		return false
	}); err != nil {
		return err
	}
	if addr == nil {
		return fmt.Errorf("no hub found")
	}
	fmt.Printf("Found %q, connecting...\n", name)
	dev, err := adapter.Connect(*addr, bluetooth.ConnectionParams{ConnectionTimeout: bluetooth.NewDuration(10 * time.Second)})
	if err != nil {
		return fmt.Errorf("connect: %w", err)
	}
	defer func() { _ = dev.Disconnect() }()
	svcs, err := dev.DiscoverServices([]bluetooth.UUID{hubService})
	if err != nil || len(svcs) == 0 {
		return fmt.Errorf("no Juno service found: %v", err)
	}
	chars, err := svcs[0].DiscoverCharacteristics([]bluetooth.UUID{hubRx, hubTx, hubGlance})
	if err != nil {
		return fmt.Errorf("discover characteristics: %w", err)
	}
	var rx, tx, glance bluetooth.DeviceCharacteristic
	var have int
	for _, c := range chars {
		switch c.UUID() {
		case hubRx:
			rx, have = c, have|1
		case hubTx:
			tx, have = c, have|2
		case hubGlance:
			glance, have = c, have|4
		}
	}
	if have != 7 {
		return fmt.Errorf("rx/tx/glance missing (got %d characteristics)", len(chars))
	}
	mtu, _ := tx.GetMTU()
	fmt.Printf("Connected, MTU %d\n", mtu)

	buf := make([]byte, 64)
	if n, err := glance.Read(buf); err != nil {
		fmt.Printf("glance read failed: %v\n", err)
	} else {
		printGlance(buf[:n])
	}

	start := time.Now()
	var j joiner
	if err := tx.EnableNotifications(func(c []byte) {
		if msg, ok := j.add(append([]byte(nil), c...)); ok {
			summarize(msg, start)
		}
	}); err != nil {
		return fmt.Errorf("subscribe to tx: %w", err)
	}

	hello, _ := json.Marshal(map[string]string{"t": "hello", "token": token, "client": "probe", "app": "probe"})
	maxChunk := 182
	if mtu > 3 {
		maxChunk = int(mtu) - 3
	}
	number := byte(0)
	send := func(what string, msg []byte) error {
		for _, c := range splitMessage(number, msg, maxChunk) {
			if _, err := rx.Write(c); err != nil {
				return fmt.Errorf("write %s: %w", what, err)
			}
		}
		number++
		return nil
	}
	if err := send("hello", hello); err != nil {
		return err
	}
	fmt.Printf("Sent hello; listening for %s\n", d)
	for i, f := range fan {
		time.Sleep(5 * time.Second)
		cmd, err := json.Marshal(map[string]any{"t": "cmd", "id": fmt.Sprintf("probe-%d", i), "fan": json.RawMessage(f)})
		if err != nil {
			return fmt.Errorf("not JSON: %s", f)
		}
		fmt.Printf("%6.1fs  > fan %s\n", time.Since(start).Seconds(), f)
		if err := send("command", cmd); err != nil {
			return err
		}
	}
	time.Sleep(d)
	return nil
}
