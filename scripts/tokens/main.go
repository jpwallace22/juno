// Command tokens generates each platform's theme from design/tokens.json (docs/DESIGN.md):
//
//	go run ./tokens          the token block in Juno/Theme.swift, and firmware/src/theme.h
//	go run ./tokens -fonts   also the hub's LVGL fonts in firmware/src/fonts (needs npx: lv_font_conv)
//
// Run from scripts/ (task design). Paths are relative to the repo root, found from there.
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
)

type tokens struct {
	Colours []struct{ Name, Light, Dark, Role string }
	Sizes   []struct {
		Name  string
		Value int
		Role  string
	}
	Type []struct {
		Name      string
		Size      int
		Weight    int
		Role      string
		HubGlyphs string
	}
	Icons     []struct{ Name, SF, Lucide string }
	IconSizes []struct {
		Name string
		Size int
		Role string
		Only []string // the icons in it; empty: all of them
	}
	// The app's alone: the hub's theme and fonts leave them out.
	PhoneColours []struct{ Name, Light, Dark, Role string }
	PhoneSizes   []struct {
		Name  string
		Value int
		Role  string
	}
	PhoneType []struct {
		Name string
		Size int
		Role string
	}
	// The watch's alone.
	WatchColours []struct{ Name, Dark, Role string }
	WatchType    []struct {
		Name string
		Size int
		Role string
	}
	// The hub's alone.
	HubColours []struct{ Name, Dark, Role string }
	HubSizes   []struct {
		Name  string
		Value int
		Role  string
	}
	HubIcons []struct{ Name, Lucide string }
}

const (
	swiftBegin = "    // BEGIN tokens: generated from design/tokens.json by `task design`. Edit that file, not this block."
	swiftEnd   = "    // END tokens"
	lvFontConv = "lv_font_conv@1.5.2"
)

// Glyphs on the hub. Digits: numbers with their signs and units; text: printable ASCII and a few marks.
var glyphs = map[string]string{
	"digits": "0x20,0x25,0x2B-0x39,0xB0,0x2013",
	"text":   "0x20-0x7E,0xB0,0xB7,0x2013,0x2014,0x2026,0x2212",
}

func main() {
	fonts := flag.Bool("fonts", false, "also generate the hub's LVGL fonts")
	flag.Parse()
	root := must(filepath.Abs(".."))
	var t tokens
	check(json.Unmarshal(must(os.ReadFile(filepath.Join(root, "design/tokens.json"))), &t))
	var codepoints map[string]int
	check(json.Unmarshal(must(os.ReadFile(filepath.Join(root, "design/fonts/lucide-codepoints.json"))), &codepoints))
	hubIcons := t.HubIcons
	for _, i := range t.Icons {
		hubIcons = append(hubIcons, struct{ Name, Lucide string }{i.Name, i.Lucide})
	}
	t.HubIcons = hubIcons
	for _, i := range t.HubIcons {
		if _, ok := codepoints[i.Lucide]; !ok {
			fail("icon %q: no codepoint for Lucide %q in design/fonts/lucide-codepoints.json", i.Name, i.Lucide)
		}
	}

	check(writeSwift(filepath.Join(root, "Juno/Theme.swift"), t))
	check(os.WriteFile(filepath.Join(root, "firmware/src/theme.h"), []byte(hubTheme(t, codepoints)), 0o644))
	fmt.Println("tokens: wrote Juno/Theme.swift (token block) and firmware/src/theme.h")
	if *fonts {
		check(makeFonts(root, t, codepoints))
	}
}

func writeSwift(path string, t tokens) error {
	src := string(must(os.ReadFile(path)))
	b, e := strings.Index(src, swiftBegin), strings.Index(src, swiftEnd)
	if b < 0 || e < b {
		return fmt.Errorf("%s: no token block (%q … %q)", path, swiftBegin, swiftEnd)
	}
	var s strings.Builder
	s.WriteString(swiftBegin + "\n")
	for _, c := range t.Colours {
		fmt.Fprintf(&s, "    static let %s = Color(light: 0x%s, dark: 0x%s)  // %s\n", c.Name, c.Light, c.Dark, c.Role)
	}
	s.WriteString("\n    enum Size {\n")
	for _, z := range t.Sizes {
		fmt.Fprintf(&s, "        static let %s: CGFloat = %d  // %s\n", z.Name, z.Value, z.Role)
	}
	s.WriteString("    }\n\n    /// Each icon's SF Symbol (the hub draws the Lucide icon of the same name).\n    enum Icon {\n")
	for _, i := range t.Icons {
		fmt.Fprintf(&s, "        static let %s = %q\n", i.Name, i.SF)
	}
	s.WriteString("    }\n\n    /// The iPhone app's own.\n    enum Phone {\n")
	for _, c := range t.PhoneColours {
		fmt.Fprintf(&s, "        static let %s = Color(light: 0x%s, dark: 0x%s)  // %s\n", c.Name, c.Light, c.Dark, c.Role)
	}
	for _, z := range t.PhoneSizes {
		fmt.Fprintf(&s, "        static let %s: CGFloat = %d  // %s\n", z.Name, z.Value, z.Role)
	}
	s.WriteString("    }\n\n    /// Text sizes on the iPhone (SF Rounded), at the standard text setting.\n    enum PhoneText: CGFloat {\n")
	for _, f := range t.PhoneType {
		fmt.Fprintf(&s, "        case %s = %d  // %s\n", f.Name, f.Size, f.Role)
	}
	s.WriteString("    }\n\n    /// The watch's own colours: it's always dark.\n    enum Watch {\n")
	for _, c := range t.WatchColours {
		fmt.Fprintf(&s, "        static let %s = Color(hex: 0x%s)  // %s\n", c.Name, c.Dark, c.Role)
	}
	s.WriteString("    }\n\n    /// The watch's own text sizes; the rest are the system's text styles.\n    enum WatchText: CGFloat {\n")
	for _, f := range t.WatchType {
		fmt.Fprintf(&s, "        case %s = %d  // %s\n", f.Name, f.Size, f.Role)
	}
	s.WriteString("    }\n")
	return os.WriteFile(path, []byte(src[:b]+s.String()+src[e:]), 0o644)
}

func hubTheme(t tokens, codepoints map[string]int) string {
	var s strings.Builder
	s.WriteString(`#pragma once
// Generated from design/tokens.json by ` + "`task design`" + ` (docs/DESIGN.md). Edit that file, not this one.
// The hub screen's theme: Juno's dark colours, sizes, fonts (Nunito) and icons (Lucide).
#include <lvgl.h>

namespace hub::theme {

`)
	for _, c := range t.Colours {
		fmt.Fprintf(&s, "inline lv_color_t %s() { return lv_color_hex(0x%s); }  // %s\n", c.Name, c.Dark, c.Role)
	}
	for _, c := range t.HubColours {
		fmt.Fprintf(&s, "inline lv_color_t %s() { return lv_color_hex(0x%s); }  // %s\n", c.Name, c.Dark, c.Role)
	}
	s.WriteString("\nnamespace size {\n")
	for _, z := range t.Sizes {
		fmt.Fprintf(&s, "constexpr int %s = %d;  // %s\n", z.Name, z.Value, z.Role)
	}
	for _, z := range t.HubSizes {
		fmt.Fprintf(&s, "constexpr int %s = %d;  // %s\n", z.Name, z.Value, z.Role)
	}
	s.WriteString("}  // namespace size\n\n}  // namespace hub::theme\n\n")
	for _, f := range t.Type {
		fmt.Fprintf(&s, "LV_FONT_DECLARE(font_%s);\n", f.Name)
	}
	for _, f := range t.IconSizes {
		fmt.Fprintf(&s, "LV_FONT_DECLARE(font_%s);\n", f.Name)
	}
	s.WriteString("\nnamespace hub::theme::font {\n")
	for _, f := range t.Type {
		fmt.Fprintf(&s, "inline const lv_font_t* %s() { return &font_%s; }  // %d px, %d: %s (%s)\n", f.Name, f.Name, f.Size, f.Weight, f.Role, f.HubGlyphs)
	}
	for _, f := range t.IconSizes {
		fmt.Fprintf(&s, "inline const lv_font_t* %s() { return &font_%s; }  // %d px: %s\n", f.Name, f.Name, f.Size, f.Role)
	}
	s.WriteString("}  // namespace hub::theme::font\n\n/// Icons: UTF-8 text in an icon font.\nnamespace hub::theme::icon {\n")
	for _, i := range t.HubIcons {
		fmt.Fprintf(&s, "constexpr const char %s[] = \"%s\";  // Lucide %s\n", i.Name, utf8Escape(codepoints[i.Lucide]), i.Lucide)
	}
	s.WriteString("}  // namespace hub::theme::icon\n")
	return s.String()
}

func utf8Escape(cp int) string {
	var s strings.Builder
	for _, b := range []byte(string(rune(cp))) {
		fmt.Fprintf(&s, "\\x%02X", b)
	}
	return s.String()
}

func makeFonts(root string, t tokens, codepoints map[string]int) error {
	out := filepath.Join(root, "firmware/src/fonts")
	type job struct {
		name, ttf, ranges, about string
		size                     int
	}
	var jobs []job
	for _, f := range t.Type {
		r, ok := glyphs[f.HubGlyphs]
		if !ok {
			return fmt.Errorf("type %q: hubGlyphs %q is not digits or text", f.Name, f.HubGlyphs)
		}
		jobs = append(jobs, job{f.Name, fmt.Sprintf("Nunito-%d.ttf", f.Weight), r,
			fmt.Sprintf("Nunito %d, %d px, %s glyphs: %s", f.Weight, f.Size, f.HubGlyphs, f.Role), f.Size})
	}
	for _, f := range t.IconSizes {
		var icons []string
		for _, i := range t.HubIcons {
			if len(f.Only) == 0 || slices.Contains(f.Only, i.Name) {
				icons = append(icons, fmt.Sprintf("0x%X", codepoints[i.Lucide]))
			}
		}
		if len(icons) == 0 {
			return fmt.Errorf("icon size %q: none of its icons exist: %q", f.Name, f.Only)
		}
		jobs = append(jobs, job{f.Name, "lucide.ttf", strings.Join(icons, ","),
			fmt.Sprintf("Lucide icons, %d px: %s", f.Size, f.Role), f.Size})
	}
	for _, j := range jobs {
		file := filepath.Join(out, "font_"+j.name+".c")
		cmd := exec.Command("npx", "-y", lvFontConv, "--font", filepath.Join("design/fonts", j.ttf),
			"--size", fmt.Sprint(j.size), "--bpp", "4", "--format", "lvgl", "--lv-include", "lvgl.h",
			"--no-compress", "-r", j.ranges, "-o", filepath.Join("firmware/src/fonts", filepath.Base(file)))
		cmd.Dir = root // relative paths: it writes them into the file
		cmd.Stderr = os.Stderr
		if err := cmd.Run(); err != nil {
			return fmt.Errorf("font %s: %w", j.name, err)
		}
		// Waveshare build only (the other boards have no screen), with a line saying what it is.
		body := string(must(os.ReadFile(file)))
		// lv_font_conv tests LV_VERSION_CHECK, which LVGL 9 no longer has, and so drops the const that
		// LV_FONT_DECLARE (theme.h, lv_conf.h) declares.
		name := "font_" + j.name
		body = strings.Replace(body, "#if LV_VERSION_CHECK(8, 0, 0)\nconst lv_font_t "+name+" = {\n#else\nlv_font_t "+name+" = {\n#endif\n",
			"const lv_font_t "+name+" = {\n", 1)
		head := fmt.Sprintf("// %s. Generated from design/tokens.json by `task design`; don't edit.\n", j.about)
		check(os.WriteFile(file, []byte(head+body), 0o644))
		fmt.Println("tokens: font", "font_"+j.name+".c")
	}
	return nil
}

func must[T any](v T, err error) T {
	check(err)
	return v
}

func check(err error) {
	if err != nil {
		fail("%v", err)
	}
}

func fail(f string, a ...any) {
	fmt.Fprintf(os.Stderr, "tokens: "+f+"\n", a...)
	os.Exit(1)
}
