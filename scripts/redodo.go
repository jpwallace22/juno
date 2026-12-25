package main

import (
	"encoding/binary"
	"fmt"
	"sync"
	"time"
)

// Read-only status poll (from aiobmsble / esphome-redodo-bms).
var redodoPoll = []byte{0x00, 0x00, 0x04, 0x01, 0x13, 0x55, 0xAA, 0x17}

// redodoFrame returns a complete frame from buf (header 00 00, total len = buf[2]+4), or nil.
func redodoFrame(buf []byte) []byte {
	if len(buf) < 4 {
		return nil
	}
	n := int(buf[2]) + 4
	if len(buf) < n {
		return nil
	}
	return buf[:n]
}

func sum8(b []byte) byte {
	var s byte
	for _, x := range b {
		s += x
	}
	return s
}

func printRedodo(f []byte) {
	le16 := func(o int) uint16 { return binary.LittleEndian.Uint16(f[o:]) }
	le32 := func(o int) uint32 { return binary.LittleEndian.Uint32(f[o:]) }
	fmt.Printf("Frame (%d bytes): %s\n", len(f), hexs(f))
	fmt.Printf("  checksum: got %02X, calc %02X\n", f[len(f)-1], sum8(f[:len(f)-1]))
	if len(f) < 100 {
		fmt.Println("  frame shorter than 100 bytes; not decoding")
		return
	}
	var cellSum int
	fmt.Print("  cells mV:")
	for i := 0; i < 16; i++ {
		if mv := le16(16 + 2*i); mv != 0 {
			cellSum += int(mv)
			fmt.Printf(" %d", mv)
		}
	}
	fmt.Printf("  (sum %.3f V)\n", float64(cellSum)/1000)
	fmt.Printf("  voltage: %.3f V (u16@12, confirmed = cell sum)  u32@8 = %.3f V (unknown)\n",
		float64(le16(12))/1000, float64(le32(8))/1000)
	fmt.Printf("  current: %+.3f A\n", float64(int32(le32(48)))/1000)
	fmt.Printf("  temps raw i16 @52..60: %d %d %d %d %d\n",
		int16(le16(52)), int16(le16(54)), int16(le16(56)), int16(le16(58)), int16(le16(60)))
	fmt.Printf("  remaining %.2f Ah / capacity %d Ah\n", float64(le16(62))/100, le32(64)/100)
	fmt.Printf("  SOC %d%%  health %d%%  cycles %d\n", le16(90), le32(92), le32(96))
	fmt.Printf("  bytes 68-71 %s  balancer %08X  faults %08X\n", hexs(f[68:72]), le32(84), le32(76))
}

func runBattery(d time.Duration, prefix string) error {
	dev, wr, nt, err := connectFFE0(prefix, d)
	if err != nil {
		return err
	}
	defer func() { _ = dev.Disconnect() }()

	var mu sync.Mutex
	var buf []byte
	got := make(chan []byte, 4)
	err = nt.EnableNotifications(func(b []byte) {
		mu.Lock()
		defer mu.Unlock()
		fmt.Printf("  notify (%d): %s\n", len(b), hexs(b))
		buf = append(buf, b...)
		if len(buf) >= 2 && (buf[0] != 0 || buf[1] != 0) {
			buf = nil // not a frame start; resync
			return
		}
		if f := redodoFrame(buf); f != nil {
			got <- append([]byte(nil), f...)
			buf = nil
		}
	})
	if err != nil {
		return fmt.Errorf("enable notify: %w", err)
	}

	for i := 0; i < 3; i++ {
		fmt.Printf("\nPoll %d: %s\n", i+1, hexs(redodoPoll))
		if _, err := wr.WriteWithoutResponse(redodoPoll); err != nil {
			if _, err = wr.Write(redodoPoll); err != nil {
				return fmt.Errorf("write: %w", err)
			}
		}
		select {
		case f := <-got:
			printRedodo(f)
		case <-time.After(5 * time.Second):
			fmt.Println("  no complete frame within 5s")
		}
		time.Sleep(2 * time.Second)
	}
	return nil
}
