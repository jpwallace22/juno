# NimBLE: connection tables

`nimble-connection-tables.patch` fixes a crash in NimBLE-Arduino 2.6.0 (2.6.1 still has it). `apply.py` applies it before
each build of the hub and the fan board, whose `platformio.ini` files pin that version.

**The bug.** `ble_gap.c` keeps five tables indexed by connection number (`slave_conn`, `g_max_tx_time` and three like it),
with room for `BLE_MAX_CONNECTIONS + 1`, and never checks the number. The ESP32's radio gives numbers beyond that: the
hub, set to 5 connections, has had 6 and 7. The write lands on the next variable, the list of pending connection updates,
and the next disconnect or timer reads it and crashes (hub, 2026-12-23).

**The fix.** The five values live in the library's own record of each connection (`struct ble_hs_conn`), found by number
and cleared with it. No table, so no number is too big. Raising `BLE_MAX_CONNECTIONS` isn't a fix: tried at 6, and 7 came up.

**To reproduce** (unpatched, everything connected): connect with `go run . hub -t 9s` in `scripts`, run `ble retry` on the
hub's console so the broadcast takes a high number, let it disconnect, and connect again.

**Updating the library.** Change the version in both `platformio.ini` files and build. Either it builds, or it stops with:

- *This version has the fix itself*: delete this folder and the `extra_scripts` lines that use it. The next major version
  has dropped these tables already (its `master`, seen 2026-12-23).
- *Still has the bug and the patch doesn't fit*: make the same change to the new source.
