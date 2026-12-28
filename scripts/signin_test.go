package main

import (
	"encoding/hex"
	"encoding/json"
	"os"
	"testing"
)

// The same examples as the hub's tests and JunoKit's.
func TestSignIn(t *testing.T) {
	file, err := os.ReadFile("../firmware/test/fixtures/sign-in.json")
	if err != nil {
		t.Fatal(err)
	}
	var ex struct {
		Key, Hello, Prove, HubProof, AppProof string
		Sealed                                []struct {
			Count       int
			JSON, Bytes string
		}
	}
	if err := json.Unmarshal(file, &ex); err != nil {
		t.Fatal(err)
	}
	unhex := func(s string) []byte {
		b, err := hex.DecodeString(s)
		if err != nil {
			t.Fatal(err)
		}
		return b
	}
	s := &signIn{key: unhex(ex.Key), hello: []byte(ex.Hello)}
	if _, err := s.seal([]byte("{}")); err == nil {
		t.Error("sealed before the hub proved itself")
	}
	prove := append([]byte(ex.Prove), unhex(ex.HubProof)...)
	proof, err := s.proof(prove)
	if err != nil {
		t.Fatal(err)
	}
	if want := `{"mac":"` + ex.AppProof + `","t":"proof"}`; string(proof) != want {
		t.Errorf("proof %s, want %s", proof, want)
	}
	if len(ex.Sealed) == 0 {
		t.Fatal("no sealed examples")
	}
	for _, m := range ex.Sealed {
		s.count = m.Count - 1
		if got, _ := s.seal([]byte(m.JSON)); hex.EncodeToString(got) != m.Bytes {
			t.Errorf("seal %d: %x", m.Count, got)
		}
	}
	prove[3] ^= 1
	if _, err := s.proof(prove); err == nil {
		t.Error("took a prove that was changed")
	}
}
