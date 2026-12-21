# Hub observability: plan

Status: agreed 2026-12-21. Item 1 done (6f89909); it decoded the crash (below).

## The crash, decoded (item 1's first use)

Report in flash: crashed in task `nimble_host` at 0x42001f5b, reading 0x40000000; firmware 2e44e9dce
(b085d4a). Decoded against a rebuild of b085d4a (same folder and settings; the fingerprint can't match
because builds embed their time, so the decode was checked by every address landing on one consistent
call chain):

- NimBLE's host task, handling an advert (`ble_gap_rx_adv_report`, `NimBLEScan::handleGapEvent`), called
  our `ScanCallbacks::onResult` (`main.cpp:97`), whose `haveName()` read the advert's data
  (`NimBLEAdvertisedDevice::findAdvField`, line 652) through a broken pointer.

Cause: a race between two tasks in NimBLE-Arduino 2.6.0 as we use it. With `setMaxResults(0)`,
`NimBLEScan::stop()` deletes every advert it holds (`clearResults()`). The main loop stops the scan before
each battery or heater visit (`pauseScan()`, every 5 minutes or more often); if the host task is inside
`onResult` with one of those adverts at that moment, it reads freed memory. Rare (a stop has to land in a
callback about a millisecond long), so about once in days, online or off. Not Wi-Fi, not Sunday's code.
Related upstream: a fixed race for stop *inside* onResult (2.0.3) and an open panic in `clearResults()`
via `stop()` (issue #302); this case (stop from another task) isn't listed as fixed.

Proposed fix (awaiting the go): keep the device list (`setMaxResults` unlimited), so `stop()` deletes
nothing; it's cleared when scanning restarts after the visit. Proven first by a stop/restart stress test
that should crash on the current setting and not on the fix.

## Why

The hub crashed at 5:50 AM on Mon 2026-12-21, 15 hours into a night with Space Beam off. The next
morning the graphs held only the hours since the crash and the clock was about 5 minutes fast. The
logs could say *that* it crashed, not *why*:

- The 15 hours of log lines before the crash were in memory and died with it (offline, nothing had
  reached the server).
- Nothing recorded where in the code it crashed.
- Memory figures reach the server only while online, and leave out the largest free block and PSRAM.

What the logs did settle:

- Only one crash in the 5 days the server holds.
- Not the offline Wi-Fi check: that code is unchanged since Wed 2026-12-16 and ran through two long
  offline stretches (about 40 h and 17 h) without a crash. A test of 100 checks in a row showed internal
  memory flat (113 KB free, largest block 47 KB, every 10 checks).
- The firmware that crashed (Sun 2026-12-20, b085d4a) was the first long run of Sunday's changes;
  through Sunday the hub had been restarted by updates every hour or so.
- Online, the previous firmware's free memory was flat at 86–87 KB through a 17-hour night.

## What the hub already has

- Log lines and a health record (uptime, free memory, lowest, Wi-Fi signal, last restart reason) on the
  server: `task logs`, `task logs -- -health`.
- A notification when the hub restarts after a crash or watchdog ("Hub restarted after a crash").
- **Crash reports saved to flash on every crash.** The chip settings already enable it and the flash
  layout has a 64 KB area for it. Nothing has ever read it. A report stays until the next crash replaces
  it, and firmware updates don't touch it.

## The plan

### 1. Read and ship crash reports

- At boot, if the flash holds a crash report: log the reason (e.g. "LoadProhibited", "abort() called"),
  the task that crashed, the crash address, the call chain, and the fingerprint of the firmware that
  crashed. The crash notification carries the reason.
- The server keeps them like any other log line, so a crash that happens offline arrives when the hub is
  back.
- Every firmware build that gets installed is archived on the Mac by its fingerprint (gitignored).
- `task crash` turns a report's addresses into source lines using the archived build.
- First use: this morning's report, decoded against a rebuild of b085d4a; the fingerprint proves whether
  the rebuild is identical before the result is trusted.
- Reads only: no change to the flash layout, installs over Wi-Fi.

### 2. A memory record that survives crashes and offline nights

- Every 15 minutes the hub notes internal memory (free, largest free block, lowest) and PSRAM (free,
  largest free block), in a ring of 24 hours kept in the chip's restart-proof memory.
- Sent to the server whenever the hub is online; after a crash, the record of the hours before it
  survives and is sent too.
- Shows a slow drain hours before it would crash anything, online or off.
- Replaces adding the same figures to the live health record (the two would carry the same numbers).

### 3. Log, graphs and clock kept through a restart

- The log and the graph history live in PSRAM that startup leaves alone; the clock is kept each second
  in restart-proof memory.
- After a restart (not a power cut) the hub carries on: lines the server never got are sent, the graphs
  are whole, the clock is a second or two from right.
- Checked at boot: a layout version and checksums; anything that doesn't add up is dropped and the hub
  starts as it does today.
- Needs a deeper chip setting (the framework rebuilds part of itself), so it's the biggest piece.
- Comes after the cause of this crash is fixed. It can't hide crashes: items 1 and 2 and the crash
  notification make every one visible and explained.
- Draft code is parked in `git stash` ("restart-proof history/log/clock").

## Order and checks

| Step | Done when |
| --- | --- |
| 1. Crash reports | This morning's crash decoded to source lines, from a rebuild whose fingerprint matches |
| Fix the crash | The cause is known from step 1; fixed and tested |
| 2. Memory record | The record reaches the server; a forced crash on the hub shows the record from before it |
| 3. Kept log, graphs, clock | A forced restart on the hub keeps all three; a power cut starts clean |

Every hub change is checked on the live hub after installing (console report, server logs), not only by
the native tests.

## Decided against

- **Changing the offline Wi-Fi check.** The logs rule it out (above). Its 100-check test command
  (`wifi cycles <n>`) stays on the hub for now.
- **Overnight USB capture.** Not practical; item 1 gets the same crash report without a laptop.
- **Separate live memory figures in the health record.** Item 2 carries them.
