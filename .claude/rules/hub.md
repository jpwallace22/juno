---
paths:
  - "firmware/**"
---
# Hub firmware

- **`lib/core` is plain C++17:** logic, wording and decisions, with no Arduino, ESP or NimBLE includes, so it's tested on the Mac.
  Time comes in as an argument. `lib/juno` is the device decoders, `lib/fanlink` the messages shared with the fan board.
  `src/` is hardware and wiring: keep it thin, and put anything worth testing in `lib/core`.
- **Tests:** `task hub:test`. New logic gets a test in `test/`, written first for a bug. `test_screen` runs the real pages: test
  taps made while something else is under way.
- **Shared state** is `hub::state`, always under `stateMu`. NimBLE callbacks run on its own task: keep them short and keep no
  pointers to its adverts.
- **Internal RAM is the scarce resource.** Big buffers go in PSRAM. Check `memory` on the console after adding one.
- **Log with `hub::log`** (`info`, `warn`, `error`): it reaches the server. Lines are cut at 150 characters. `console.printf` is only for replies.
- Only the Waveshare board exists: environments `waveshare`, `waveshare-ota` and `bench`.
- NimBLE is pinned and patched (`patches/README.md`). Changing the version means reading that first.
