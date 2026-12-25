package main

import (
	"encoding/binary"
	"fmt"
	"sync"
	"time"
)

// Read-only Velit heater queries (from dwestcott/velit-ble). No control commands are sent.
const (
	velitStatus   = 0x0A
	velitSensors  = 0x0B
	velitFirmware = 0x6A
)

// velitFrame builds 55 | LEN | master(4) | slave(4) | FUNC | DATA | CHK_hi CHK_lo,
// LEN = bytes after itself, CHK = 16-bit sum of all preceding bytes.
func velitFrame(fn byte, data ...byte) []byte {
	f := []byte{0x55, byte(11 + len(data)), 0, 0, 0, 1, 0, 0, 0, 0x2D, fn}
	f = append(f, data...)
	var s uint16
	for _, b := range f {
		s += uint16(b)
	}
	return append(f, byte(s>>8), byte(s))
}

// parseVelit validates AA ... 53 46 FUNC DATA CHK(2). Returns func and payload.
func parseVelit(b []byte) (fn byte, payload []byte, err error) {
	if len(b) < 16 {
		return 0, nil, fmt.Errorf("short (%d)", len(b))
	}
	if b[0] != 0xAA || b[10] != 0x53 || b[11] != 0x46 {
		return 0, nil, fmt.Errorf("bad header")
	}
	var s uint16
	for _, x := range b[:len(b)-2] {
		s += uint16(x)
	}
	if got := binary.BigEndian.Uint16(b[len(b)-2:]); got != s {
		return 0, nil, fmt.Errorf("checksum got %04X calc %04X", got, s)
	}
	return b[12], b[13 : len(b)-2], nil
}

var velitFaults = []string{"none", "ignition failure", "flame out", "voltage", "heat exchanger temp",
	"ignition sensor", "outlet sensor", "fuel pump", "fan", "inlet sensor", "glow plug",
	"ambient temp", "altitude", "fan blockage", "CO exceeded", "LIN comm"}
var velitStates = []string{"Standby", "Running", "Cooling down", "Overtemp standby", "Cleaning", "Clean complete"}

func lookup(t []string, i int) string {
	if i >= 0 && i < len(t) {
		return t[i]
	}
	return fmt.Sprintf("?%d", i)
}

func printVelit(fn byte, p []byte, fahrenheit *bool) {
	switch fn {
	case velitStatus:
		if len(p) < 7 {
			break
		}
		*fahrenheit = p[3] >= 40 // it takes 4-37 °C or 40-99 °F
		mode := map[byte]string{1: "Manual", 2: "Thermostat"}[p[1]]
		unit := "C"
		if *fahrenheit {
			unit = "F"
		}
		fmt.Printf("  STATUS: %s, mode %s, gear %d, set %d°%s, power %dW, pump %.1fHz, fault: %s\n",
			lookup(velitStates, int(p[4])), mode, p[2], p[3], unit, p[5], float64(p[6])/10, lookup(velitFaults, int(p[0])))
		return
	case velitSensors:
		if len(p) < 13 {
			break
		}
		be := func(o int) uint16 { return binary.BigEndian.Uint16(p[o:]) }
		temp := func(o int) string {
			raw := be(o)
			if raw == 0xFFFF {
				return "n/a"
			}
			if *fahrenheit {
				return fmt.Sprintf("%d°F (raw %d)", int(raw)-60, raw)
			}
			return fmt.Sprintf("%d°C (raw %d)", int(raw)-50, raw)
		}
		fmt.Printf("  SENSORS: supply %.1fV, inlet %s, casing %s, outlet %s, fan %d rpm, altitude %d, fault: %s\n",
			float64(be(1))/10, temp(5), temp(7), temp(9), be(3), int16(be(11)), lookup(velitFaults, int(p[0]))) // altitude is signed
		return
	case velitFirmware:
		if len(p) >= 16 {
			v := binary.BigEndian.Uint16(p[14:])
			if v == 0xFFFF {
				fmt.Printf("  FIRMWARE: n/a (payload %s)\n", hexs(p))
			} else {
				fmt.Printf("  FIRMWARE: %d.%02d\n", v/100, v%100)
			}
			return
		}
	}
	fmt.Printf("  func %02X payload %s\n", fn, hexs(p))
}

func runHeater(d time.Duration, prefix string) error {
	dev, wr, nt, err := connectFFE0(prefix, d)
	if err != nil {
		return err
	}
	defer func() { _ = dev.Disconnect() }()

	var mu sync.Mutex
	var buf []byte
	fahrenheit := false
	err = nt.EnableNotifications(func(b []byte) {
		mu.Lock()
		defer mu.Unlock()
		fmt.Printf("  notify (%d): %s\n", len(b), hexs(b))
		if len(b) > 0 && b[0] == 0xAA {
			buf = nil
		}
		buf = append(buf, b...)
		if fn, p, err := parseVelit(buf); err == nil {
			printVelit(fn, p, &fahrenheit)
			buf = nil
		} else if len(buf) > 128 {
			buf = nil
		}
	})
	if err != nil {
		return fmt.Errorf("enable notify: %w", err)
	}

	queries := [][]byte{
		velitFrame(velitStatus, 0x00),
		velitFrame(velitSensors, 0x00),
		velitFrame(velitFirmware, 0x01),
	}
	for round := 0; round < 2; round++ {
		for _, q := range queries {
			fmt.Printf("\nSend: %s\n", hexs(q))
			if _, err := wr.Write(q); err != nil {
				if _, err = wr.WriteWithoutResponse(q); err != nil {
					return fmt.Errorf("write: %w", err)
				}
			}
			time.Sleep(1500 * time.Millisecond)
		}
	}
	time.Sleep(time.Second)
	return nil
}
