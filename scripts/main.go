// Command probe is a Mac-side BLE probe for the Juno van devices.
// These only read. `fan` can also act on the real fan: press, do and times press its buttons, timing changes
// how long a press lasts, and update turns the board's Wi-Fi on.
//
//	go run . scan     [-t 15s]            list nearby BLE devices
//	go run . victron  [-t 30s] [-key HEX] decode Victron Instant Readout
//	go run . battery  [-name R-12]        poll the Redodo BMS
//	go run . heater   [-name VELIT]       query the Velit heater status
//	go run . hub      [-t 30s]            the hub's Juno service: glance, hello, then messages
//	go run . fan      [press|do|times …]  the roof fan's board: its broadcast, or REAL button presses
package main

import (
	"flag"
	"fmt"
	"os"
	"time"

	"tinygo.org/x/bluetooth"
)

var adapter = bluetooth.DefaultAdapter

func main() {
	if len(os.Args) < 2 {
		usage()
	}
	cmd, args := os.Args[1], os.Args[2:]
	fs := flag.NewFlagSet(cmd, flag.ExitOnError)
	timeout := fs.Duration("t", 30*time.Second, "how long to scan/listen")
	key := fs.String("key", "", "Victron advertisement key (hex); default: $JUNO_VICTRON_KEY or victron.local.key")
	name := fs.String("name", "", "advertised-name prefix to connect to")
	must(fs.Parse(args), "read the options")

	must(adapter.Enable(), "enable Bluetooth")

	var err error
	switch cmd {
	case "scan":
		err = runScan(*timeout)
	case "victron":
		err = runVictron(*timeout, *key)
	case "hub":
		err = runHub(*timeout, fs.Args())
	case "battery":
		err = runBattery(*timeout, or(*name, "R-12"))
	case "heater":
		err = runHeater(*timeout, or(*name, "VELIT"))
	case "fan":
		err = runFan(*timeout, fs.Args())
	default:
		usage()
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "error:", err)
		os.Exit(1)
	}
}

func usage() {
	fmt.Fprintln(os.Stderr, "usage: go run . scan|victron|battery|heater|hub|fan [-t 30s] [-key HEX] [-name PREFIX]\n"+
		"       fan                       its broadcast\n"+
		"       fan press <button> [n]    as the hub does: sign in, press, time it\n"+
		"       fan do <button|seconds>...  presses and waits in order, printing what it draws\n"+
		"       fan times <hold>/<pause>... [presses]  how quick presses can be (running at speed 3; 36 at each)\n"+
		"       fan update                turn its Wi-Fi on for an update (then: proven)\n"+
		"       fan timing <tap> <power> <hold> <gap> [<step> <step gap>]\n"+
		"       fan stranger              no secret, a wrong one, silence: the board must hang up each time")
	os.Exit(2)
}

func or(s, def string) string {
	if s == "" {
		return def
	}
	return s
}

func must(err error, what string) {
	if err != nil {
		fmt.Fprintf(os.Stderr, "%s: %v\n", what, err)
		os.Exit(1)
	}
}
