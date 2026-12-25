---
paths:
  - "fan-board/**"
  - "firmware/lib/fanlink/**"
  - "firmware/lib/core/src/fan*"
  - "firmware/src/roof_fan.*"
  - "scripts/fan.go"
---
# Roof fan

- **The board presses buttons and reports measurements.** Modes, timers, retries and decisions are the hub's (`lib/core` `fan.h`).
- A held button blocks the fan's own keypad and remote: every path, restarts included, must let go.
- `fanlink` is compiled into both the hub and the board. Changing it means updating both, so keep old and new able to talk.
- **Log with `hublink::note`:** the hub passes it on to `task logs`. A new kind goes at the end of `fanlink::Note::What`, with its
  words in `fanlink::text`.
- Test against the simulated fan (`firmware/test/test_fan/sim_fan.h`), never the real one without the owner's yes.
- `task fan:test`, and `task hub:test` for the hub's half.
