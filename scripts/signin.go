package main

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
)

// Signing in to the hub over Bluetooth as an app does (docs/MESSAGES.md, "Signing in").

// bluetoothKey comes from $JUNO_BLUETOOTH_KEY, else firmware/include/secrets.h. Never printed.
func bluetoothKey() ([]byte, error) {
	text := os.Getenv("JUNO_BLUETOOTH_KEY")
	if text == "" {
		file, err := os.ReadFile(filepath.Join("..", "firmware", "include", "secrets.h"))
		if err != nil {
			return nil, errors.New("no Bluetooth key: set JUNO_BLUETOOTH_KEY or create firmware/include/secrets.h")
		}
		if m := regexp.MustCompile(`(?m)^#define BLUETOOTH_KEY "([^"]*)"`).FindSubmatch(file); m != nil {
			text = string(m[1])
		}
	}
	key, err := hex.DecodeString(text)
	if err != nil || len(key) != sha256.Size {
		return nil, errors.New("BLUETOOTH_KEY isn't 64 hex digits")
	}
	return key, nil
}

func mac(key []byte, parts ...[]byte) []byte {
	h := hmac.New(sha256.New, key)
	for _, p := range parts {
		h.Write(p)
	}
	return h.Sum(nil)
}

func littleEndian(n int) []byte { return binary.LittleEndian.AppendUint32(nil, uint32(n)) }

// signIn is one sign-in: hello, the hub's prove, our proof, and then everything sealed.
type signIn struct {
	key, hello, transcript, seals []byte
	count                         int
}

func newSignIn(key []byte, client string) (*signIn, error) {
	n := make([]byte, 16)
	if _, err := rand.Read(n); err != nil {
		return nil, err
	}
	hello, err := json.Marshal(map[string]string{"t": "hello", "n": hex.EncodeToString(n), "client": client, "app": client})
	return &signIn{key: key, hello: hello}, err
}

// proof checks that it's the hub, from its prove, and returns our answer.
func (s *signIn) proof(prove []byte) ([]byte, error) {
	at := len(prove) - sha256.Size
	if at <= 0 {
		return nil, errors.New("the hub's prove is too short")
	}
	t := sha256.New()
	for _, part := range [][]byte{s.hello, prove[:at]} {
		t.Write(littleEndian(len(part)))
		t.Write(part)
	}
	s.transcript = t.Sum(nil)
	if !hmac.Equal(prove[at:], mac(s.key, []byte("juno hub 1"), s.transcript)) {
		return nil, errors.New("wrong key: the hub couldn't prove it has ours")
	}
	s.seals = mac(s.key, []byte("juno seal 1"), s.transcript)
	return json.Marshal(map[string]string{"t": "proof", "mac": hex.EncodeToString(mac(s.key, []byte("juno app 1"), s.transcript))})
}

// seal wraps a message for the hub. Nothing until it has proved itself.
func (s *signIn) seal(msg []byte) ([]byte, error) {
	if s.seals == nil {
		return nil, fmt.Errorf("not signed in")
	}
	s.count++
	count := littleEndian(s.count)
	out := append([]byte{1}, count...)
	out = append(out, mac(s.seals, []byte("app"), count, msg)[:16]...)
	return append(out, msg...), nil
}
