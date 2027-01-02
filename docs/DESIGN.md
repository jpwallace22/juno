# Juno design system

One set of design tokens for every screen Juno has: the iPhone app, the watch and the hub's
touchscreen, with the same theming within reason. Nobody picks colours or sizes on the fly in a screen's
code.

## The design canvas

[The canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk) is the source of truth for how every screen looks. If the app
differs from it, the app is wrong.

| Page | Holds |
|---|---|
| `<screen>`: Phone, Hub, Watch, CarPlay | What the app must look like now, in every state. Nothing unfinished |
| `<screen>::<feature>`, such as `Phone::Graph touch` | Work in progress on that screen, from the first sketch until it's done. One page for each screen a feature touches |
| Design system | The tokens |

When the work is done, its page is merged into `<screen>`: the screen's own artboards change to show it, and the `::` page is deleted. The
canvas means what it draws, not the markup behind it. How to work with it: `/new-ui`.

**Where to find each screen:** [the design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk):
[hub dashboard](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-HubHome),
[hub heater page](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-HubHeaterNext),
[phone home](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneHome) and its
[heater and fan tiles](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneTileStates),
the watch's [home](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-WatchHome), [fan](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-WatchFan) and
[heater](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-WatchHeater) pages,
[token sheet](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-Tokens).
A thing already designed on one screen is copied exactly to the others.

## Tokens

The source is `design/tokens.json`. `task design` writes the token block in `Juno/Theme.swift` (app and
watch), `firmware/src/theme.h` (hub) and the hub's fonts. Change a value
in the tokens file, never in a generated file.

- **Colour.** Grounds: background, card, cardEdge (also tracks and key fills), ink, muted. Device
  colours: forest (battery), mustard (solar; warnings), apricot (heater, inside), glacier (fridge), teak
  (propane), dusk (Starlink), teal (roof fan), peony (the van's locks and engine), muted (air), rust (critical, faults). The `…Fill` colours are a card's background up to its reading, already mixed with the card's colour. Light and dark values; the watch and
  the hub use dark.
- **Type.** The app uses SF Rounded; the hub uses Nunito, the nearest open-licence font (Apple's licence
  keeps SF fonts on Apple hardware). Hub scale: display 128, hero 88, value 40, word 34, heading 24, body 18, detail
  15, title 15 (sentence case, not spaced), age 13. Heavy weights; numbers in tabular figures. The phone's own sizes and colours are the `phone…` sections of the tokens file: `Theme.Phone` and
  `Theme.PhoneText` in the app; the watch's own are the `watch…` sections (`Theme.Watch`, `Theme.WatchText`). The hub's theme leaves them out. The `hub…` sections are the hub's alone, and the app leaves those out.
- **Shape and space.** Card radius 20, card gap 10, screen margin 12, card padding 16,
  meters 8 high and capsule-shaped, touch targets at least 64.
- **Pictures.** The Level page's van and scenery are the SVGs in `design/pictures`; `task design` packs them for the hub, and copies the van from
  above for the iPhone's leveling.
- **Icons.** SF Symbols in the app; Lucide line icons on the hub, mapped one-to-one in the tokens, each
  in its device's colour.

## A card

- **Header:** icon and title (sentence case) in the device's colour, and on the right a dot
  in the same colour (a chevron if it opens a page).
- **Value:** big, its unit smaller and muted. Some cards lead with a word instead (air: "Good"; the
  heater's state), and the number goes on the detail line.
- **Detail:** one line (lows, highs and totals since midnight, with "today", or on the phone the
  [day's name](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneHomeOfflineDay) if the hub hasn't been heard since; a reading's other numbers), a meter, and a 24-hour
  sparkline where the hub has the series. On the phone, a stat row below a hairline. On the hub's dashboard and the phone's home the backdrop takes the meter's and the sparkline's place.
- **Backdrop,** on the hub's dashboard and the phone's home: a card's background is its reading, in the device's `…Fill` colour. An amount is a level: the battery from the left,
  propane from the bottom, in `lowFill` or `criticalFill` when the hub says so. Solar is today's sun, 5 AM at the left edge to 9 PM at the right, as high as the week's best, and empty from
  midnight, like "Wh today". The fridge is its last 24 hours. It's quiet, so that solid colour still means running, and it fades with an old reading.
- **Inside** has no card and no title: its last 24 hours are a horizon from the screen's left edge to now, over a ground that fades away behind the line below. The dot
  sits at its end. It's never outlined and has no age: it fades with its line when the reading is old. On the phone the ground runs down behind the van's buttons, and VoiceOver still says "Inside". On the hub the high and low are beside the temperature; at 100° and over it drops to hero size.
- **Fault line:** when the device itself reports a fault (battery protection, a charger error, a heater
  fault, the dish's own alert), a warning triangle and the hub's words, in rust, take the detail line's
  place on the hub (cut short with "…"); on the phone it's a line at the bottom of the card. The hub words
  it (`readings.h`); no screen decides one. No fault lines for the sensors' own state.
- **When the battery runs out** ([home](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneHomeRunsOutSoon),
  [battery page](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneBatteryRunsOutFull)) is at the right end of its detail line, on the watch under its percentage: ∞, a time or a dash. Its colour is its own, amber then
  red as it gets near, whatever the percentage's. The phone's battery page has it big, with "at 10%", the time to full while it's charging, and the forecast's age once that's old.
- **Data only:** no advice, no filler.

**States:**

| State | Looks like |
|---|---|
| Live | Filled dot, no age |
| Stale | Value faded, outlined dot, its age beside it ("1m", "2h", "1d"; never seconds) |
| Warning | Value amber (mustard) |
| Critical | Value rust |
| Fault | Card outlined in rust, the fault line (above) |
| Never heard | A dash, greyed, no dot. The card or page is still there |

**On the watch** there are four pages: home, the van's buttons, the fan and the heater. Home is the van at a glance: inside and the battery, the heater's and fan's tiles (a tap opens their
pages), then solar, fridge, propane and air by icon. Solar, fridge and propane have
the same backdrops, in the watch's own `…Fill` colours (`Theme.Watch`). There are no dots: an old reading is faded, with its age beside it. A fault's tile
has only its start ("Fault 14"); the device's page has all of it.

## A finger on a graph

Touching a graph, in the phone's sheets or on the hub's screen, puts a line at the nearest reading, with a dot where it meets the graph and its
value and time in a pill above ([phone](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneGraphTouch),
[hub](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-HubGraphTouchHome)). On Space Beam's days it's a day and its data, and the other bars fade.

- One at a time. A touch anywhere else clears it. On the phone it stays until then; the hub's goes 5 s after the finger lifts, so the wall never
  keeps hiding a reading.
- **Phone:** a tap or a sideways drag. The pill takes the place of the graph's title and never moves anything.
- **Hub's dashboard:** touching Inside, Battery, Solar or Fridge anywhere turns all of it into its last 24 hours as a
  graph, with times under it. On the Heater, Fan and Space Beam pages the graph keeps its size; Space Beam's meter gives way to the pill.
- A point is the average of its half hour, so it can differ from the day's low or high. Where there's no reading: a dash and the time. Until the hub
  knows the time, its pill has the value alone.
- Drawn in one place each: `TouchGraph` on the canvas, `GraphTouch.swift` and `DayGraph` on the phone, `GraphTouch` and `CardGraph` in the hub's `ui.h`.

## The van's buttons

Lock, Unlock and Start, a row on the phone's home screen ([mockup](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-PhoneHome)). One tap does it: no
sheet, no confirming. **They never say whether the van is locked,** as nobody knows: Ram doesn't report it for this van.

They're bare, an icon and a word, until one has something to say:

| The button that was tapped | Means |
|---|---|
| Outlined in peony, "Unlocking…" | Under way |
| A tick, "Unlocked", for 2 s | The van did it. Then "Unlock" again |
| Outlined in rust, "Didn't unlock" and why | It didn't happen. For 2 s, then "Unlock" again |
| Outlined in rust, "No answer", "Unlock was sent" | It may have happened. Also for 2 s |
| Solid peony, "Stop" and the minutes left | Juno's remote start is running |

When it's over, the phone or watch that was tapped gives a haptic: the system's "success" when the van did it, its "error" for "Didn't unlock"
and "No answer". It comes whatever page is open, but only while Juno is on screen.

Each is 64 high at the usual text size. The horizon above takes the height that's left, and isn't drawn where there isn't enough (the largest text).

On the watch they're page 2, one under another, 48 high. The icon stays, with no tick, and a failure is a line under all three: the
button itself goes back to what it does.

## CarPlay

The iPhone's small widget and leveling's Live Activity ([mockups](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#page-carplay)).

- **The widget** is one grid: the battery and amps, solar and inside, then its two buttons, with every icon in one of two columns, the words beside them
  on one line, and the same gap between all the rows. CarPlay gives it about 152 pt square with almost no margin, cuts off anything outside that, and
  shows it at more than twice its size, so the buttons are only 24 high.
- One dot and age, top right, for its oldest reading, the fan's included. iOS redraws it rarely, so the age shows from a minute, and the numbers fade
  only after an hour. A tap on them gets new ones. CarPlay leaves the card out: quiet text and buttons are see-through cream there, for any wallpaper.
- **The fan's button** only turns it off, lid included. Solid teal: running, or its lid open. Outlined in teal: turning off. Outlined in rust: it didn't,
  for a minute. Grey "Fan off" still works, as it can be out of date.
- **Level** says "Stop" while leveling is on, and "No hub", outlined in rust, for a minute when the hub didn't answer.
- **Leveling** shows the Level page's words in its order, front to back on top, with the van's front at the top, as you sit in it. Solid green: level both ways. A dash: no current reading.
  CarPlay's tile is about 238 x 81 pt and shows a background tint only faintly, so the tile paints its own. A smaller one has only the numbers. At the top of the phone's screen it's always on black.

## The heater, the fan and Space Beam

Readable at a glance, without reading. The words and looks come from the hub's state alone: JunoKit's `DeviceState` in the app,
`device_state.h` on the hub: two copies, so change both. A solid card has its own pressed shade.

| Look | Means |
|---|---|
| Solid device colour | Running or, for Space Beam, online, and nothing else. Never an old reading |
| Outlined in the device's colour | On and waiting, starting or cooling down. Space Beam: on, with no internet |
| Grey, no set temperature | Off. Space Beam: offline |
| Outlined in rust, the problem in words | A fault, or a command that didn't happen. If it's running it stays solid |

The bar on the right is the fan's speed or, in Manual, the heater's level: higher is more. The inside temperature is
the heater's sensor, and the section's one dot is its age; the air beside it is another sensor, so it says its own age when
it alone is old. Space Beam is "Offline" when the hub can't reach the dish, and when the hub's last word on it is old. After a hub restart it's a
dash until the hub has looked for the van's Wi-Fi. Controls are neutral:
a device's colour never marks "Turn on" or a chosen mode. While the heater shuts down its button says "Cooling down", and a tap
still turns it on. On the hub's heater page the box says "Starting…" until the heater confirms, and a command that didn't
happen says why in place of the set temperature.
