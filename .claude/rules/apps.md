---
paths:
  - "Juno/**"
  - "PhoneWidgets/**"
  - "Watch/**"
  - "WatchWidgets/**"
  - "Shared/**"
  - "JunoKit/**"
---
# iPhone and watch

- **Show, don't work out.** No thresholds, estimates or states of the app's own: use the hub's `level`, `state`, `eta`, `warn` and
  `freshS`. If the snapshot lacks something, add it on the hub (`/hub-message`). Formatting a value is fine.
  For the van's locks and engine it's the server's `van` (`docs/MESSAGES.md`, "The van").
- **Don't keep hub data** in `UserDefaults` or anywhere else. The exceptions: the complication's last reading, and what the
  iPhone's widget draws (`WidgetState`), since iOS draws both without the app.
- **Taps are optimistic:** shown at once, and kept until the hub has them; its state (`want`, the fan's) shows them from there. One is rolled
  back, with the reason, only when the hub's list of presses says it failed or can't have arrived (JunoKit `Presses`, `HeaterControl`,
  `FanControl`); a lost connection proves nothing. An older hub has no list, and its `ack` decides.
  Don't change this behaviour as a side effect of a visual change.
- **Log with `Log`** (`Juno/Log.swift`): `info` and `warn` reach `task logs`; `note` stays on the device, for what's normal and
  repeats. A connection that fails or changes is `info`, once, not on every retry. A new way to send a command logs `CommandLog.line(id, …)`.
- **Which way to the hub** is `HubSession`'s decision alone (`docs/MESSAGES.md`, "Bluetooth or the server"). Never send a command both ways.
  Exceptions, both from the iPhone's widget, with Juno in the background: leveling is Bluetooth only, and the fan off goes over Bluetooth if it's
  signed in within 3 s, else by `POST /cmd`.
- Logic goes in JunoKit, where `task app:test` covers it; views stay thin.
- Colours, type and spacing come from `Theme`. No raw `Color.gray` or `.system(size:)`.
- **The simulators run demo data** (`DemoData.swift`). `-liveHub` connects to the real van: see Safety in `CLAUDE.md`.
- Check watch screens on the 49 mm simulator only. No layouts for small watches.
- A new file needs `xcodegen generate`; the watch's shared files are listed one by one in `project.yml`.
