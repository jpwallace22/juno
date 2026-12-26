---
name: diagnose
description: Find why something in Juno misbehaved, from its logs, health record and crash reports. Use for any crash, restart, dropped connection, missed or late command, wrong or stale reading, missing notification or gap in a graph, before forming a theory or changing code.
---
# Diagnose

Evidence first, then a failing test, then the fix. Everything here only reads.

## 1. Pin down when

Get the time from the owner's words or the logs, and allow a few minutes either side. `git log --since` shows what changed.

## 2. Read what's recorded

| Question | Command |
|---|---|
| What happened | `task logs -- -since 2:49pm -until 3:10pm` (also `-since 3h`, `-src hub`, `server`, `phone` or `watch`) |
| What became of a tap | `task trace` lists the last day's commands with their ids; `task trace -- 3fa9c1d2` follows one through every side |
| Restarts, memory, Wi-Fi signal | `task logs -- -health -since 1d` |
| The last crash, as source lines | `task crash` |
| What the server holds now | `task status` |
| Notifications | The server's `problem …` and `push …` lines in `task logs`; the hub's active ones: console `problems` |

The server keeps 14 days. The hub sends its lines when Space Beam is on, so a quiet stretch may only mean it was offline: they
arrive later, with their own times.

On the van's Wi-Fi, the hub answers directly:

    (sleep 1; printf 'report\r\n'; sleep 2) | nc -w 5 junohub.local 23

Useful: `report`, `mode`, `clients`, `problems`, `memory`, `crash`, `settings`, `history 20`, `fan`. Never `heater …` or `fan {…}`.

## 3. Follow the path

A tap goes: app → Bluetooth, or the server → hub → device, and the answer comes back as an `ack`. Find the last step that has a
line. The server logs `command …`; the hub logs `remote: …` or `screen: …`, then the outcome.

`task trace` follows one command through all of them by its ID. If the evidence isn't there, say so and propose the log line that
would have shown it.

## 4. Report before fixing

Give the timeline with times and quoted lines, the cause, and how sure you are. Keep "measured" apart from "likely". Check
`docs/internal/BUGS.md` if it exists: it may be known.

Before proposing new code, check whether a setting or library default is the cause or the cure (`CLAUDE.md`, "Working here"), and
say which you checked. The hub's lost Bluetooth messages looked like they needed a send queue; the library's buffer pool was just too small.

Then stop unless the owner has asked for the fix. The fix starts with a test that fails for this cause, and ends with a log line
if this one was hard to see.
