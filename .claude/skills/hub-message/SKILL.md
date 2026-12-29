---
name: hub-message
description: Add or change anything sent between the hub, server, iPhone and watch - a snapshot field, command, setting, history column, notification or message type. Use whenever a client needs a value it doesn't have, or a message's shape changes.
---
# Change a hub message

One contract, written in C++, TypeScript and Swift. `docs/MESSAGES.md` is the reference.

## First

- The hub works the value out, including its wording and thresholds. If a client would have to compare or calculate, send the answer.
- **Only add.** The hub, server and phone are updated at different times, so each must cope with the others being older: new
  fields are optional, history values go on the end of the row, nothing is renamed or reused.
- Keep it small: snapshots go out every 5 seconds, over Bluetooth or a metered link.

## Then, in this order

1. `docs/MESSAGES.md`: the field, its unit, and when it's missing.
2. Hub logic and its test: `firmware/lib/core/src` (what a reading means: `readings`; settings: `hub_settings`; history:
   `sample_row`; notifications: `problem_catalog`; the fan: `fan_messages`).
3. Hub message: `firmware/src/messages.cpp`. `mock.cpp` if the bench should show it.
4. Server: types in `server/src/protocol.ts`; `van.ts` only if it routes it, and the module that keeps it (`docs/ARCHITECTURE.md`, "Inside each part"). Commands and snapshots pass through as sent.
5. JunoKit: `VanSnapshot.swift` or `HubProtocol.swift`, optional, with a test that a message without it still decodes.
6. `Juno/Van.swift` takes it in `apply`; `Juno/DemoData.swift` gets a realistic value.
7. The watch: the same `Van`. The complication reads the 34-byte `glance`, a separate layout (`docs/MESSAGES.md`, "Glance").

## Prove it

Use **one example file that every side's tests read**, as `firmware/test/fixtures/fan.json` is. Don't copy cases by hand: they
drift. JunoKit's `hub-snap.json` is a whole snapshot from the real hub (2026-12-25, its private values replaced): add a new
field to it.

Run `task check`. Tell the owner what has to be installed, and in which order.
