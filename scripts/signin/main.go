// Command signin gives the hub a new Starlink sign-in, which it reads the data usage with (docs/HUB.md, "Data usage"):
//
//	task hub:sign-in                      from the clipboard, which is then cleared
//	task hub:sign-in -- -from FILE        from a file, which is left alone
//
// The sign-in is a secret. It's never printed, and it goes to two places: www.starlink.com, to see that it works, and the
// hub, over the van's Wi-Fi.
package main

import (
	"bufio"
	"flag"
	"fmt"
	"net"
	"net/http"
	"os"
	"os/exec"
	"regexp"
	"strconv"
	"strings"
	"time"
)

const (
	hub   = "junohub.local:23"
	check = "https://www.starlink.com/api/auth/auth/refresh-token"
)

var (
	cookieRe = regexp.MustCompile(`(Starlink\.Com\.Access\.V1(?:C\d)?)=([^;\s'"]+)`)
	usageRe  = regexp.MustCompile(`^usage +([\d.]+) of ([\d.]+) GB`)
)

func main() {
	from := flag.String("from", "", "a file to read it from, instead of the clipboard")
	flag.Parse()

	where, text := "on the clipboard", []byte(nil)
	var err error
	if *from != "" {
		where = "in " + *from
		text, err = os.ReadFile(*from)
	} else {
		text, err = exec.Command("pbpaste").Output()
	}
	stop(err)
	signIn := cookies(string(text))
	if signIn == "" {
		stop(fmt.Errorf("No Starlink sign-in %s. Nothing changed.", where)) //nolint:staticcheck // said to a person as it is
	}
	if *from == "" {
		stop(exec.Command("pbcopy").Run()) // with nothing to copy: cleared
		fmt.Println("Sign-in read from the clipboard, clipboard cleared")
	}
	stop(accepted(signIn))
	fmt.Println("Starlink accepts it")
	stop(send(signIn))
}

// cookies finds the part of a copied Cookie header (or a whole copied request) that the hub needs; empty if it isn't whole.
func cookies(text string) string {
	found := map[string]string{}
	for _, m := range cookieRe.FindAllStringSubmatch(text, -1) {
		found[m[1]] = m[2]
	}
	const name = "Starlink.Com.Access.V1"
	if found[name] == "" {
		return ""
	}
	out := name + "=" + found[name]
	if n, ok := strings.CutPrefix(found[name], "chunks-"); ok {
		count, err := strconv.Atoi(n)
		if err != nil {
			return ""
		}
		for i := 1; i <= count; i++ {
			part := name + "C" + strconv.Itoa(i)
			if found[part] == "" {
				return ""
			}
			out += "; " + part + "=" + found[part]
		}
	}
	return out
}

func accepted(signIn string) error {
	req, err := http.NewRequest(http.MethodGet, check, nil)
	if err != nil {
		return err
	}
	req.Header.Set("Cookie", signIn)
	req.Header.Set("User-Agent", "JunoHub/1.0")
	res, err := (&http.Client{Timeout: 15 * time.Second}).Do(req)
	if err != nil {
		return fmt.Errorf("Can't ask Starlink: %w. Nothing changed.", err) //nolint:staticcheck // said to a person
	}
	_ = res.Body.Close()
	if res.StatusCode != http.StatusOK {
		return fmt.Errorf("Starlink doesn't accept it (HTTP %d). Nothing changed.", res.StatusCode) //nolint:staticcheck // the same
	}
	return nil
}

// send saves it on the hub, then waits for the hub to have used it.
func send(signIn string) error {
	c, err := net.DialTimeout("tcp", hub, 10*time.Second)
	if err != nil {
		return fmt.Errorf("Can't reach the hub: %w. Nothing changed.", err) //nolint:staticcheck // said to a person
	}
	defer func() { _ = c.Close() }()
	if _, err := fmt.Fprintf(c, "sign-in %s\n", signIn); err != nil {
		return err
	}
	stop(c.SetReadDeadline(time.Now().Add(60 * time.Second)))
	saved := false
	lines := bufio.NewScanner(c)
	for lines.Scan() { // the hub's report comes every 10 s
		l := strings.TrimSpace(lines.Text())
		if said, ok := strings.CutPrefix(l, "sign-in: "); ok {
			if said != "saved" {
				return fmt.Errorf("The hub says: %s", said) //nolint:staticcheck // said to a person
			}
			saved = true
			fmt.Println("Saved on the hub")
		}
		if m := usageRe.FindStringSubmatch(l); saved && m != nil {
			fmt.Printf("%s / %s GB\n", m[1], m[2])
			return nil
		}
	}
	if !saved {
		return fmt.Errorf("The hub didn't answer") //nolint:staticcheck // said to a person
	}
	return fmt.Errorf("The hub has no figure from Starlink yet: task logs says why") //nolint:staticcheck // the same
}

func stop(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
