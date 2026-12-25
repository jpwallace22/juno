package main

import (
	"crypto/aes"
	"crypto/cipher"
	"testing"
)

func TestVelitFrame(t *testing.T) {
	cases := map[string][]byte{
		"550C00000001000000 2D0A000099": velitFrame(0x0A, 0x00),
		"550C00000001000000 2D0B00009A": velitFrame(0x0B, 0x00),
		"550C00000001000000 2D6A0100FA": velitFrame(0x6A, 0x01),
	}
	for want, got := range cases {
		w := ""
		for _, c := range want {
			if c != ' ' {
				w += string(c)
			}
		}
		if hexs(got) != w {
			t.Errorf("got %s want %s", hexs(got), w)
		}
	}
}

func TestVelitParseRoundTrip(t *testing.T) {
	// Synthetic response: AA LEN addr(8) 53 46 0A + 7 status bytes + chk
	b := []byte{0xAA, 0x13, 0, 0, 0, 1, 0, 0, 0, 0x2D, 0x53, 0x46, 0x0A, 0, 2, 3, 22, 1, 100, 25}
	var s uint16
	for _, x := range b {
		s += uint16(x)
	}
	b = append(b, byte(s>>8), byte(s))
	fn, p, err := parseVelit(b)
	if err != nil || fn != 0x0A || len(p) != 7 || p[3] != 22 {
		t.Fatalf("fn=%x p=%x err=%v", fn, p, err)
	}
}

func TestRedodoPollChecksum(t *testing.T) {
	if sum8(redodoPoll[:7]) != redodoPoll[7] {
		t.Fatal("poll checksum mismatch")
	}
}

func TestVictronDecryptAndParse(t *testing.T) {
	key := []byte{0x7b, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
	// Plain solar record: Bulk, no error, 13.25V, +4.2A, yield 120 (=1200Wh), PV 57W, load n/a(0x1FF)
	plain := []byte{3, 0, 0x2D, 0x05, 42, 0, 120, 0, 57, 0, 0xFF, 0x01}
	iv := uint16(0x1234)
	block, _ := aes.NewCipher(key)
	ctr := make([]byte, 16)
	ctr[0], ctr[1] = byte(iv), byte(iv>>8)
	ct := make([]byte, len(plain))
	cipher.NewCTR(block, ctr).XORKeyStream(ct, plain) // single block: identical to LE counter
	adv := append([]byte{0x10, 0x02, 0x56, 0xA0, 0x01, byte(iv), byte(iv >> 8), key[0]}, ct...)

	model, rt, got, err := decryptVictron(adv, key)
	if err != nil || model != 0xA056 || rt != 1 {
		t.Fatalf("model=%x rt=%x err=%v", model, rt, err)
	}
	s := parseSolar(got)
	if s.ChargeState != 3 || s.BatteryV != 13.25 || s.BatteryA != 4.2 || s.YieldTodayWh != 1200 || s.PVWatts != 57 || s.HasLoad {
		t.Fatalf("bad parse: %+v", s)
	}
	if _, _, _, err := decryptVictron(adv, append([]byte{0}, key[1:]...)); err == nil {
		t.Fatal("expected key mismatch")
	}
}

// The hub link's framing (docs/MESSAGES.md, "Over Bluetooth"): same rules as firmware/lib/core/framing.
func TestHubFramingRoundTrip(t *testing.T) {
	for _, maxChunk := range []int{20, 182, 514} {
		for _, n := range []int{0, 1, 700, 4000} {
			msg := make([]byte, n)
			for i := range msg {
				msg[i] = byte('a' + i%26)
			}
			var j joiner
			var got []byte
			var done bool
			chunks := splitMessage(9, msg, maxChunk)
			for i, c := range chunks {
				if len(c) > maxChunk || c[0] != 9 || int(c[1]) != i || int(c[2]) != len(chunks) {
					t.Fatalf("chunk %d header %v (max %d)", i, c[:3], maxChunk)
				}
				got, done = j.add(c)
			}
			if !done || string(got) != string(msg) {
				t.Fatalf("max %d, len %d: round trip failed", maxChunk, n)
			}
		}
	}
}

// The same bytes as the hub's and board's own test (firmware/test/test_fanlink).
func TestFanMessages(t *testing.T) {
	onAir := []byte{0xC8, 0x33, 0x2E, 0xFB, 0xD4, 0xC3, 0xB2, 0xA1, 0x02, 0x01, 0, 0, 0x05}
	want := fanReport{millivolts: 13256, shunt: -1234, boot: 0xA1B2C3D4, lastPress: 258, autoLight: true, sensor: true}
	if r, ok := parseFanBroadcast(0xFFFF, append([]byte("JF\x01"), onAir...)); !ok || r != want {
		t.Errorf("broadcast: got %+v %v", r, ok)
	}
	flags := append([]byte{}, onAir...)
	flags[12] = 0x18
	if r := parseFanReport(flags); !r.wifi || !r.trial || r.sensor || r.autoLight {
		t.Errorf("wifi and trial: got %+v", r)
	}
	if _, ok := parseFanBroadcast(0xFFFF, append([]byte("JG\x01"), onAir...)); ok {
		t.Error("someone else's broadcast accepted")
	}
	if r, _, _, ok := parseFanTell(append([]byte{1}, onAir...)); !ok || r == nil || *r != want {
		t.Errorf("told report: got %+v %v", r, ok)
	}
	if r, result, n, ok := parseFanTell([]byte{2, 4, 0x0D, 0x0C, 0x0B, 0x0A}); !ok || r != nil || result != 4 || n != 0x0A0B0C0D {
		t.Errorf("answer: got %v %d %x %v", r, result, n, ok)
	}
	if got := hexs(fanPress(0x01020304, 7)); got != "020403020107" {
		t.Errorf("press: got %s", got)
	}
	if got := hexs(fanTiming(150, 750, 3500, 300)); got != "039600EE02AC0D2C01" {
		t.Errorf("timing: got %s", got)
	}
	if got := hexs(fanTiming(150, 750, 3500, 100, 100, 50)); got != "039600EE02AC0D640064003200" {
		t.Errorf("timing with the steps' own: %s", got)
	}
}

func TestFanTimes(t *testing.T) {
	list, presses, err := parseFanTimes([]string{"150/100", "80/70"})
	if err != nil || presses != 36 || len(list) != 2 || list[0] != (fanTimes{150, 100}) || list[1] != (fanTimes{80, 70}) {
		t.Errorf("two to try: %v %d %v", list, presses, err)
	}
	if _, presses, err := parseFanTimes([]string{"100/50", "300"}); err != nil || presses != 300 {
		t.Errorf("300 presses: %d %v", presses, err)
	}
	if _, presses, _ := parseFanTimes([]string{"100/50", "40"}); presses != 48 { // it always ends at speed 3
		t.Errorf("40 presses became %d", presses)
	}
	for _, bad := range [][]string{{}, {"36"}, {"36", "100/50"}, {"100/"}, {"0/50"}, {"100/50", "-1"}, {"70000/50"}} {
		if _, _, err := parseFanTimes(bad); err == nil {
			t.Errorf("%q was taken", bad)
		}
	}
}

func TestFanFault(t *testing.T) {
	for _, c := range []struct {
		from, want, got int
		say             string
	}{{3, 9, 9, ""}, {9, 3, 3, ""}, {3, 9, 8, "1 missed"}, {9, 3, 5, "2 missed"}, {3, 9, 10, "1 too many"}, {9, 3, 2, "1 too many"}} {
		if got := fanFault(c.from, c.want, c.got); got != c.say {
			t.Errorf("%d to %d, wanted %d: %q, not %q", c.from, c.got, c.want, got, c.say)
		}
	}
}

// Readings from the real fan (docs/fan-recordings.local, and 2026-12-24 while charging).
func TestFanSpeedAtAnyVoltage(t *testing.T) {
	for _, c := range []struct {
		volts, amps float64
		speed       int
	}{{12.79, 0.485, 3}, {14.09, 0.5125, 3}, {13.35, 0.936, 4}, {12.27, 3.154, 9}, {12.25, 3.89, 10}} {
		r := fanReport{millivolts: uint16(c.volts * 1000), shunt: int16(c.amps * 0.010 / 2.5e-6)}
		if got := fanSpeed(r.watts()); got != c.speed {
			t.Errorf("%.2f V %.3f A: speed %d, not %d (%.1f W)", c.volts, c.amps, got, c.speed, r.watts())
		}
	}
}
