// Command pictures packs design/pictures/*.svg into firmware/src/pictures.cpp, for the hub's Level page.
//
//	go run ./pictures     from scripts/ (task design); needs rsvg-convert (brew install librsvg)
//
// The iPhone reads SVGs: the two its leveling shows are copied into its widgets' assets.
//
// Each picture is runs of one colour: flat drawings pack to about a tenth. The hub unpacks them once, at startup.
package main

import (
	"bytes"
	"fmt"
	"image/png"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

func main() {
	root, err := filepath.Abs("..")
	check(err)
	files, err := filepath.Glob(filepath.Join(root, "design/pictures/*.svg"))
	check(err)
	var cpp, h strings.Builder
	about := "// Generated from design/pictures by `task design`. Edit the SVGs, not this file.\n"
	cpp.WriteString(about + "#include \"pictures.h\"\n\nnamespace hub::pictures {\n")
	h.WriteString("#pragma once\n" + about + `#include <cstddef>
#include <cstdint>

/// The Level page's drawings, packed as runs: how many pixels, their RGB565 colour, their alpha (0-255).
/// level_page.cpp makes an image of one.
namespace hub::pictures {
struct Packed {
    uint16_t w, h;
    const uint16_t* runs;
    size_t count;  // of runs, three numbers each
};
`)
	for _, f := range files {
		name := strings.TrimSuffix(filepath.Base(f), ".svg")
		raw, err := exec.Command("rsvg-convert", f).Output()
		check(err)
		img, err := png.Decode(bytes.NewReader(raw))
		check(err)
		b := img.Bounds()
		type run struct{ n, colour, alpha int }
		var runs []run
		for y := b.Min.Y; y < b.Max.Y; y++ {
			for x := b.Min.X; x < b.Max.X; x++ {
				r, g, bl, a := img.At(x, y).RGBA() // premultiplied, 16 bits
				c, al := 0, int(a>>8)
				if al > 0 {
					five := func(v uint32, max uint32) int { return int((v*max + a/2) / a) }
					c = five(r, 31)<<11 | five(g, 63)<<5 | five(bl, 31)
				}
				if n := len(runs); n > 0 && runs[n-1].colour == c && runs[n-1].alpha == al && runs[n-1].n < 65535 {
					runs[n-1].n++
				} else {
					runs = append(runs, run{1, c, al})
				}
			}
		}
		fmt.Fprintf(&cpp, "\nstatic const uint16_t %sRuns[] = {", name)
		for i, r := range runs {
			if i%12 == 0 {
				cpp.WriteString("\n    ")
			}
			fmt.Fprintf(&cpp, "%d,%d,%d,", r.n, r.colour, r.alpha)
		}
		fmt.Fprintf(&cpp, "\n};\nconst Packed %s = {%d, %d, %sRuns, %d};\n", name, b.Dx(), b.Dy(), name, len(runs))
		fmt.Fprintf(&h, "extern const Packed %s;\n", name)
		fmt.Printf("pictures: %s %dx%d, %d KB packed\n", name, b.Dx(), b.Dy(), len(runs)*6/1024)
	}
	cpp.WriteString("\n}  // namespace hub::pictures\n")
	h.WriteString("}  // namespace hub::pictures\n")
	check(os.WriteFile(filepath.Join(root, "firmware/src/pictures.cpp"), []byte(cpp.String()), 0o644))
	check(os.WriteFile(filepath.Join(root, "firmware/src/pictures.h"), []byte(h.String()), 0o644))
	for _, name := range []string{"vanTop", "lampTop"} {
		svg, err := os.ReadFile(filepath.Join(root, "design/pictures", name+".svg"))
		check(err)
		check(os.WriteFile(filepath.Join(root, "PhoneWidgets/Assets.xcassets", name+".imageset", name+".svg"), svg, 0o644))
	}
}

func check(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "pictures:", err)
		os.Exit(1)
	}
}
