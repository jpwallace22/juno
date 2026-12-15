# Juno design system

One set of design tokens for every screen Juno has: the iPhone app, the watch and the hub's
touchscreen. Platforms use the same theming within reason; nobody picks colours or sizes on the fly
in a screen's code. Approved mockups (2026-12-14):
[Juno hub screen](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk) (dashboard, heater page and the
token sheet).

## Tokens

The source is `design/tokens.json`. Each platform's theme file is generated from it (`task tokens`)
and committed: `Juno/ThemeTokens.swift` for the app and watch, `firmware/src/theme.h` for the hub.
Change a value in the tokens file, never in a generated file.

- **Colour.** Grounds: background, card, cardEdge (also tracks and key fills), ink, muted. Device
  colours: forest (battery, good), mustard (solar, stale), apricot (heater, inside), glacier (fridge),
  teak (propane), dusk (Starlink), rust (faults, warnings). Light and dark values; the watch and the
  hub use dark.
- **Type.** The app uses SF Rounded; the hub uses Nunito, the nearest open-licence font (Apple's
  licence keeps SF fonts on Apple hardware). Scale on the hub: hero 88, value 40, word 34, body 18,
  detail 15, title 13 (capitals, spaced). Heavy weights; numbers in tabular figures.
- **Shape and space.** Card radius 20, accent edge 5, card gap 10, screen margin 12, card padding
  14–16, meters 8 high and capsule-shaped, touch targets at least 64.
- **Icons.** SF Symbols in the app; Lucide line icons on the hub (open licence), each device's in its
  own colour.

## A card

Icon and title in the device's colour, an accent edge, and on the right a status dot (a chevron if
it opens a page). The dot is always the card's own colour: **filled while the reading is live, an
outline once it's stale**, and only then the reading's age beside it ("1m", "2h", "1d"; never
seconds, never "now"). Then the value, big, with its unit smaller and muted;
then one line of detail, a meter or a 24-hour sparkline where the data has one. Data only, no advice.

States: **live** (filled dot, no age); **stale** (value greyed, outlined dot, the age); **warning**
(value and edge in rust); **never heard** (a dash, greyed, no dot).

## Plan

1. **The hub screen (now).** Tokens file and generator; LVGL 9.2 → 9.5 or later, checked with
   `screen stress`; Nunito and the icons as LVGL fonts; card, meter and sparkline components; the
   dashboard and the heater page as mocked up. Sparklines come from the hub's 7-day history.
2. **The phone app's cards to match (built 2026-12-15).** Do not start until step 1 is finished and the user has
   signed it off on the hub.** Bring the app's cards in line with the new design (sparklines,
   meters, the card states), using the same tokens. The watch follows where it fits.
