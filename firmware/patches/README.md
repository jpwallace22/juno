# Library patches

`apply.py` applies these before each build of the hub and the fan board, whose `platformio.ini` files pin the versions. If one
doesn't fit any more, the build stops.

## WebSockets: a limit on agreeing encryption

`websockets-handshake-limit.patch` (WebSockets 2.7.3, the hub only) adds one line. The library makes its secure connection itself, in the
hub's `internet` task, and offers no way to limit that step: the framework's 120 s applies, and the watchdog restarts the hub at 60. The limit
is `JUNO_TLS_HANDSHAKE_S` in `firmware/platformio.ini`. If a newer version has a setting for it, use that and delete the patch.

## NimBLE: connection tables

`nimble-connection-tables.patch` fixes a crash in NimBLE-Arduino 2.6.0 (2.6.1 still has it).

**The bug.** `ble_gap.c` keeps five tables indexed by connection number (`slave_conn`, `g_max_tx_time` and three like it),
with room for `BLE_MAX_CONNECTIONS + 1`, and never checks the number. The ESP32's radio gives numbers beyond that: the
hub, set to 5 connections, has had 6 and 7. The write lands on the next variable, the list of pending connection updates,
and the next disconnect or timer reads it and crashes (hub, 2026-12-23).

**The fix.** The five values live in the library's own record of each connection (`struct ble_hs_conn`), found by number
and cleared with it. No table, so no number is too big. Raising `BLE_MAX_CONNECTIONS` isn't a fix: tried at 6, and 7 came up.

**To reproduce** (unpatched, everything connected): connect with `go run . hub -t 9s` in `scripts`, run `ble retry` on the
hub's console so the broadcast takes a high number, let it disconnect, and connect again.

**Updating the library.** Change the version in both `platformio.ini` files and build. If the patch doesn't fit, look in the new
`ble_gap.c`: with `slave_conn[` and `g_max_tx_time[` gone, it has the fix itself, so delete the patch (the next major version has, seen on
its `master` 2026-12-23). Otherwise make the same change to the new source.
