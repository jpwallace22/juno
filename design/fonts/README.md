# Fonts for the hub screen

- `Nunito-700/800/900.ttf`: static weights cut from Google Fonts' variable Nunito (`Nunito[wght].ttf`,
  SIL Open Font License, `Nunito-OFL.txt`) with fontTools `varLib.instancer`.
- `lucide.ttf`: the Lucide icon font from `lucide-static` 1.91.0 (ISC, `Lucide-LICENSE.txt`).
  `lucide-codepoints.json` lists the codepoints of the icons in `design/tokens.json`; for a new icon,
  add its codepoint from that package's `font/codepoints.json`.

`task tokens:fonts` turns these into LVGL fonts in `firmware/src/fonts/` (lv_font_conv), at the sizes
and weights in `design/tokens.json`.
