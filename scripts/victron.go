package main

import (
	"crypto/aes"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"strings"
	"time"

	"tinygo.org/x/bluetooth"
)

const victronCompanyID = 0x02E1

type solarReading struct {
	ChargeState                          int     // -1 = n/a
	Error                                int     // -1 = n/a
	BatteryV                             float64 // NaN-free: Valid flags below
	BatteryA                             float64
	YieldTodayWh                         int
	PVWatts                              int
	LoadA                                float64
	HasV, HasA, HasYield, HasPV, HasLoad bool
}

var chargeStates = map[int]string{
	0: "Off", 2: "Fault", 3: "Bulk", 4: "Absorption", 5: "Float", 6: "Storage",
	7: "Equalize", 245: "Starting up", 246: "Repeated absorption", 247: "Recondition",
	248: "BatterySafe", 252: "External control",
}

func loadVictronKey(flagKey string) ([]byte, error) {
	k := flagKey
	if k == "" {
		k = os.Getenv("JUNO_VICTRON_KEY")
	}
	if k == "" {
		b, err := os.ReadFile("victron.local.key")
		if err != nil {
			return nil, errors.New("no key: pass -key, set JUNO_VICTRON_KEY, or create scripts/victron.local.key")
		}
		k = string(b)
	}
	key, err := hex.DecodeString(strings.TrimSpace(k))
	if err != nil || len(key) != 16 {
		return nil, fmt.Errorf("key must be 32 hex chars (16 bytes)")
	}
	return key, nil
}

// decryptVictron decrypts an Instant Readout payload (manufacturer data after the company ID).
// Layout: [0:2] prefix, [2:4] model (LE), [4] record type, [5:7] IV (LE), [7] key[0], [8:] ciphertext.
func decryptVictron(data, key []byte) (model uint16, recType byte, plain []byte, err error) {
	if len(data) < 9 || data[0] != 0x10 {
		return 0, 0, nil, errors.New("not an Instant Readout record")
	}
	model = uint16(data[2]) | uint16(data[3])<<8
	recType = data[4]
	iv := uint16(data[5]) | uint16(data[6])<<8
	if data[7] != key[0] {
		return model, recType, nil, fmt.Errorf("key mismatch (adv says %02X, key starts %02X)", data[7], key[0])
	}
	block, err := aes.NewCipher(key)
	if err != nil {
		return
	}
	ct := data[8:]
	plain = make([]byte, len(ct))
	// AES-CTR with a 128-bit little-endian counter starting at iv.
	ctr := make([]byte, 16)
	ctr[0], ctr[1] = byte(iv), byte(iv>>8)
	ks := make([]byte, 16)
	for off := 0; off < len(ct); off += 16 {
		block.Encrypt(ks, ctr)
		for i := off; i < len(ct) && i < off+16; i++ {
			plain[i] = ct[i] ^ ks[i-off]
		}
		for i := 0; i < 16; i++ { // little-endian increment
			ctr[i]++
			if ctr[i] != 0 {
				break
			}
		}
	}
	return model, recType, plain, nil
}

// bitReader reads LSB-first bit fields, as in Victron's spec.
type bitReader struct {
	b   []byte
	pos int
}

func (r *bitReader) u(n int) uint32 {
	var v uint32
	for i := 0; i < n; i++ {
		byteI, bitI := r.pos/8, r.pos%8
		if byteI < len(r.b) && r.b[byteI]>>bitI&1 == 1 {
			v |= 1 << i
		}
		r.pos++
	}
	return v
}

func (r *bitReader) s(n int) int32 {
	v := r.u(n)
	if v&(1<<(n-1)) != 0 {
		return int32(v) - int32(1<<n)
	}
	return int32(v)
}

func parseSolar(p []byte) solarReading {
	r := &bitReader{b: p}
	var s solarReading
	cs, er := int(r.u(8)), int(r.u(8))
	s.ChargeState, s.Error = cs, er
	if cs == 0xFF {
		s.ChargeState = -1
	}
	if er == 0xFF {
		s.Error = -1
	}
	if v := r.s(16); v != 0x7FFF {
		s.BatteryV, s.HasV = float64(v)/100, true
	}
	if a := r.s(16); a != 0x7FFF {
		s.BatteryA, s.HasA = float64(a)/10, true
	}
	if y := r.u(16); y != 0xFFFF {
		s.YieldTodayWh, s.HasYield = int(y)*10, true
	}
	if w := r.u(16); w != 0xFFFF {
		s.PVWatts, s.HasPV = int(w), true
	}
	if l := r.u(9); l != 0x1FF {
		s.LoadA, s.HasLoad = float64(l)/10, true
	}
	return s
}

func (s solarReading) String() string {
	st := "n/a"
	if s.ChargeState >= 0 {
		st = chargeStates[s.ChargeState]
		if st == "" {
			st = fmt.Sprintf("state %d", s.ChargeState)
		}
	}
	f := func(ok bool, format string, v any) string {
		if !ok {
			return "n/a"
		}
		return fmt.Sprintf(format, v)
	}
	return fmt.Sprintf("%-11s err=%d  batt %s %s  PV %s  today %s  load %s",
		st, s.Error,
		f(s.HasV, "%.2fV", s.BatteryV), f(s.HasA, "%+.1fA", s.BatteryA),
		f(s.HasPV, "%dW", s.PVWatts), f(s.HasYield, "%dWh", s.YieldTodayWh),
		f(s.HasLoad, "%.1fA", s.LoadA))
}

func runVictron(d time.Duration, flagKey string) error {
	key, err := loadVictronKey(flagKey)
	if err != nil {
		return err
	}
	fmt.Printf("Listening for Victron Instant Readout for %s...\n", d)
	var lastIV string
	var count int
	err = scanFor(d, func(r bluetooth.ScanResult) bool {
		for _, m := range r.ManufacturerData() {
			if m.CompanyID != victronCompanyID {
				continue
			}
			data := append([]byte(nil), m.Data...)
			if len(data) >= 7 && hexs(data[5:7]) == lastIV {
				return false // same broadcast repeated
			}
			model, rt, plain, err := decryptVictron(data, key)
			if err != nil {
				fmt.Printf("%s  %-20s raw=%s  %v\n", time.Now().Format("15:04:05"), r.LocalName(), hexs(data), err)
				continue
			}
			lastIV = hexs(data[5:7])
			count++
			if rt != 0x01 {
				fmt.Printf("%s  model %04X record type %02X (not solar) plain=%s\n", time.Now().Format("15:04:05"), model, rt, hexs(plain))
				continue
			}
			fmt.Printf("%s  model %04X  %s\n", time.Now().Format("15:04:05"), model, parseSolar(plain))
		}
		return false
	})
	if err == nil && count == 0 {
		fmt.Println("No Victron advertisements decoded. Is Instant Readout enabled and VictronConnect closed?")
	}
	return err
}
