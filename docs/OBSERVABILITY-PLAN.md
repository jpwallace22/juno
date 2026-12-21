# Hub observability: plan

Status: agreed 2026-12-21. Item 1 done (6f89909); it decoded the crash, now fixed (73a043c). Items 2 and 3 done.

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

Fixed 2026-12-21: the scan hears only the van's five devices (the radio's filter, from the addresses in
`secrets.h`), and the library keeps them (`setMaxResults` unlimited, restarts keep the list), so nothing is
ever deleted while a callback may read it. Proven with console `scan cycles <n>` (the scan stopped and
restarted n times with adverts flowing, each callback held 5 ms to widen the window): the old setting
crashed 17 seconds in with Monday's exact report (same address, same calls, exact fingerprint match); the
fix ran 1,000 stops and 4,746 adverts without a restart, and all five devices report.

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
- Done 2026-12-21: a sample a minute after boot, then every 15 minutes, as a "memory:" log line; console
  `memory` shows the latest. Checked on the hub: the record survived a forced watchdog restart (`test
  watchdog`), and the crash report caught that restart too (its reason trimmed to the first sentence).
  Re-logging what was taken offline before a crash is covered by the native tests (it needs a crash
  while offline to show live).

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
- Guards (risks weighed 2026-12-21):
  - **Restart loop:** if kept data ever crashed the hub as it started, it would crash on every start. After
    two unplanned restarts in a row that restored, each within 5 minutes of starting, the hub starts fresh
    (fail-safe) until it has run 5 minutes.
  - **Wrong times reaching the server:** nothing is sent until the internet time has confirmed the clock
    this boot; the hub logs how far off the restored clock was. The server only takes minutes newer than
    its own, so kept history can only fill gaps, never overwrite.
  - **Bad kept data:** magic numbers, a layout version, checksums, and entries in order; a last boot longer
    than 60 days is dropped. Anything that fails starts fresh, as before.
  - **Off switch:** console `keep off` (a setting; from the next restart the hub behaves as without
    keeping), `keep on`.
- Done 2026-12-21. Checked on the hub: a forced watchdog restart kept 8,835 minutes of history and the
  clock (confirmed by the internet 16 s later; it was 60 s slow, the minute `test watchdog` freezes the
  loop); two more within 5 minutes hit the fail-safe; after 5 minutes' running the next one restored
  again; `keep off` started fresh. The server's history across all of it: in order, no duplicates, gaps
  only where the hub was down. Not shown live (native tests only): log lines kept offline through a
  crash, and a power cut (restart-proof memory loses everything without power; the checks reject it).
- Known limit: after a watchdog (a frozen loop), kept history and log times can be up to a minute early,
  since the last kept second is when the loop froze.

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
