package main

import "testing"

func TestCookies(t *testing.T) {
	const whole = "Starlink.Com.Access.V1=chunks-2; Starlink.Com.Access.V1C1=a.b-c_=; Starlink.Com.Access.V1C2=dd"
	for name, c := range map[string]struct{ in, want string }{
		"a Cookie header":    {"x=1; Starlink.Com.Sso=no; " + whole + "; y=2", whole},
		"a copied request":   {"curl 'https://www.starlink.com/' -b 'x=1; " + whole + "' -H 'accept: */*'", whole},
		"not split":          {"Starlink.Com.Access.V1=zz", "Starlink.Com.Access.V1=zz"},
		"half of it":         {"Starlink.Com.Access.V1=chunks-2; Starlink.Com.Access.V1C1=aa", ""},
		"another cookie":     {"Starlink.Com.Sso=abc", ""},
		"something else":     {"hello", ""},
		"an empty clipboard": {"", ""},
	} {
		if got := cookies(c.in); got != c.want {
			t.Errorf("%s: got %q, want %q", name, got, c.want)
		}
	}
}

func TestUsageLine(t *testing.T) {
	m := usageRe.FindStringSubmatch("usage    37.6 of 300 GB since Dec 4, 2s ago (task stack free 9000 B)")
	if m == nil || m[1] != "37.6" || m[2] != "300" {
		t.Errorf("got %v", m)
	}
}
