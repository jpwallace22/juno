# Juno design system

One set of design tokens for every screen Juno has: the iPhone app, the watch and the hub's
touchscreen, with the same theming within reason. Nobody picks colours or sizes on the fly in a screen's
code.

**Approved mockups:** [the design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk):
[hub dashboard](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Main),
[hub heater page](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Heater),
[phone cards, dark](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Phone) and
[light](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneLight),
[watch Air page](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Watch),
[token sheet](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Tokens).
New UI is mocked up there and approved before it's built; a thing already designed on one screen is
copied exactly to the others.

## Tokens

The source is `design/tokens.json`. `task tokens` writes the token block in `Juno/Theme.swift` (app and
watch) and `firmware/src/theme.h` (hub); `task tokens:fonts` also builds the hub's fonts. Change a value
in the tokens file, never in a generated file.

- **Colour.** Grounds: background, card, cardEdge (also tracks and key fills), ink, muted. Device
  colours: forest (battery), mustard (solar; warnings), apricot (heater, inside), glacier (fridge), teak
  (propane), dusk (Starlink), teal (roof fan), muted (air), rust (critical, faults). Light and dark values; the watch and
  the hub use dark.
- **Type.** The app uses SF Rounded; the hub uses Nunito, the nearest open-licence font (Apple's licence
  keeps SF fonts on Apple hardware). Hub scale: hero 88, heroSmall 72, value 40, word 34, heading 24, body 18, detail
  15, title 13 (capitals, spaced). Heavy weights; numbers in tabular figures.
- **Shape and space.** Card radius 20, accent edge 5, card gap 10, screen margin 12, card padding 16,
  meters 8 high and capsule-shaped, touch targets at least 64.
- **Icons.** SF Symbols in the app; Lucide line icons on the hub, mapped one-to-one in the tokens, each
  in its device's colour.

## A card

- **Header:** icon and title (capitals) in the device's colour, an accent edge, and on the right a dot
  in the same colour (a chevron if it opens a page).
- **Value:** big, its unit smaller and muted. Some cards lead with a word instead (air: "Good"; the
  heater's state), and the number goes on the detail line.
- **Detail:** one line (lows and highs with "24 h", a reading's other numbers), a meter, and a 24-hour
  sparkline where the hub has the series. On the phone, a stat row below a hairline.
- **Fault line:** when the device itself reports a fault (battery protection, a charger error, a heater
  fault, the dish's own alert), a warning triangle and the hub's words, in rust, take the detail line's
  place on the hub (cut short with "…"); on the phone it's a line at the bottom of the card. The hub words
  it (`readings.h`); no screen decides one. No fault lines for the sensors' own state.
- **Data only:** no advice, no filler.

**States:**

| State | Looks like |
|---|---|
| Live | Filled dot, no age |
| Stale | Value faded, outlined dot, its age beside it ("1m", "2h", "1d"; never seconds) |
| Warning | Value and edge amber (mustard) |
| Critical | Value and edge rust |
| Fault | Edge rust, the fault line (above) |
| Never heard | A dash, greyed, no dot |
