package main

import (
	"encoding/hex"
	"fmt"
	"sort"
	"strings"
	"sync"
	"time"

	"tinygo.org/x/bluetooth"
)

var (
	svcFFE0    = bluetooth.New16BitUUID(0xFFE0)
	charNotify = bluetooth.New16BitUUID(0xFFE1)
	charWrite  = bluetooth.New16BitUUID(0xFFE2)
)

// scanFor runs a scan for d, calling fn for each advertisement. fn returns true to stop early.
func scanFor(d time.Duration, fn func(bluetooth.ScanResult) bool) error {
	timer := time.AfterFunc(d, func() { _ = adapter.StopScan() })
	defer timer.Stop()
	return adapter.Scan(func(a *bluetooth.Adapter, r bluetooth.ScanResult) {
		if fn(r) {
			_ = a.StopScan()
		}
	})
}

func runScan(d time.Duration) error {
	type seen struct {
		name string
		rssi int16
		mfg  []string
		svcs []string
	}
	var mu sync.Mutex
	devs := map[string]*seen{}
	fmt.Printf("Scanning %s...\n", d)
	err := scanFor(d, func(r bluetooth.ScanResult) bool {
		mu.Lock()
		defer mu.Unlock()
		s := devs[r.Address.String()]
		if s == nil {
			s = &seen{}
			devs[r.Address.String()] = s
		}
		if n := r.LocalName(); n != "" {
			s.name = n
		}
		s.rssi = r.RSSI
		if m := r.ManufacturerData(); len(m) > 0 {
			s.mfg = nil
			for _, e := range m {
				s.mfg = append(s.mfg, fmt.Sprintf("%04X:%s", e.CompanyID, hex.EncodeToString(e.Data)))
			}
		}
		if u := r.ServiceUUIDs(); len(u) > 0 {
			s.svcs = nil
			for _, x := range u {
				s.svcs = append(s.svcs, x.String())
			}
		}
		return false
	})
	if err != nil {
		return err
	}
	keys := make([]string, 0, len(devs))
	for k := range devs {
		keys = append(keys, k)
	}
	sort.Slice(keys, func(i, j int) bool { return devs[keys[i]].rssi > devs[keys[j]].rssi })
	for _, k := range keys {
		s := devs[k]
		fmt.Printf("%4d dBm  %-28s %s\n", s.rssi, or(s.name, "(no name)"), k)
		if len(s.svcs) > 0 {
			fmt.Printf("          services: %s\n", strings.Join(s.svcs, ", "))
		}
		for _, m := range s.mfg {
			fmt.Printf("          mfg: %s\n", m)
		}
	}
	return nil
}

// connectFFE0 finds a device whose name starts with prefix and returns its FFE0 write/notify chars.
func connectFFE0(prefix string, d time.Duration) (bluetooth.Device, bluetooth.DeviceCharacteristic, bluetooth.DeviceCharacteristic, error) {
	var dev bluetooth.Device
	var wr, nt bluetooth.DeviceCharacteristic
	var addr *bluetooth.Address
	var found string

	fmt.Printf("Looking for %q...\n", prefix)
	if err := scanFor(d, func(r bluetooth.ScanResult) bool {
		if strings.HasPrefix(r.LocalName(), prefix) {
			a := r.Address
			addr, found = &a, r.LocalName()
			return true
		}
		return false
	}); err != nil {
		return dev, wr, nt, err
	}
	if addr == nil {
		return dev, wr, nt, fmt.Errorf("no device named %q* found (is its own app still connected?)", prefix)
	}
	fmt.Printf("Found %s, connecting...\n", found)
	dev, err := adapter.Connect(*addr, bluetooth.ConnectionParams{ConnectionTimeout: bluetooth.NewDuration(10 * time.Second)})
	if err != nil {
		return dev, wr, nt, fmt.Errorf("connect: %w", err)
	}
	svcs, err := dev.DiscoverServices([]bluetooth.UUID{svcFFE0})
	if err != nil || len(svcs) == 0 {
		_ = dev.Disconnect()
		return dev, wr, nt, fmt.Errorf("service FFE0 not found: %v", err)
	}
	chars, err := svcs[0].DiscoverCharacteristics([]bluetooth.UUID{charNotify, charWrite})
	if err != nil {
		_ = dev.Disconnect()
		return dev, wr, nt, fmt.Errorf("discover characteristics: %w", err)
	}
	var gotW, gotN bool
	for _, c := range chars {
		switch c.UUID() {
		case charWrite:
			wr, gotW = c, true
		case charNotify:
			nt, gotN = c, true
		}
	}
	if !gotW || !gotN {
		_ = dev.Disconnect()
		return dev, wr, nt, fmt.Errorf("FFE1/FFE2 missing (got %d chars)", len(chars))
	}
	fmt.Println("Connected; FFE0/FFE1/FFE2 present.")
	return dev, wr, nt, nil
}

func hexs(b []byte) string {
	return strings.ToUpper(hex.EncodeToString(b))
}
