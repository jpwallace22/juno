---
name: hub-hardware
description: Change hub or fan-board code that touches hardware - sensors, I2C, Bluetooth, Wi-Fi, the display, touch, flash, memory or tasks - and check it on the live hub. Use for changes in firmware/src or fan-board/src, and before saying a hub update works.
---
# Change hub hardware code

The Mac tests cover logic, not drivers. A driver that builds can still read zeros.

## Before

- Read the datasheet or library source, not memory. The board and pins are in `docs/HUB.md`, "Hardware"; read "Things that have
  bitten us" there too.
- Move whatever can be tested into `lib/core` and test it there. For a bug, a failing test or an on-demand console command that
  reproduces it comes first.
- Note today's values (`report`, `memory`), to compare.

## Install

`task check`, then `task hub:deploy` (Mac on the van's Wi-Fi). Install once, with a finished change: no trial versions. A new
version goes back to the old one if it doesn't prove itself. The fan's board (`task fan:deploy`) moves nothing by itself, but ask first.

## Check on the live hub

    (sleep 1; printf 'report\r\n'; sleep 2) | nc -w 5 junohub.local 23

| Changed | Check |
|---|---|
| Anything | `report`: every device has a recent, believable reading. `task logs -- -since 10m`: no new warnings or restarts |
| A sensor | Its values against the ones from before |
| Bluetooth | All of this: `task hub:check-bluetooth`; console `ble retry`; `task hub:check-bluetooth` again; `clients` shows the phone signed in, with Wi-Fi on and off; all five sensors, and the fan if it's on |
| Memory, tasks, buffers | `memory`: lowest free internal RAM hasn't dropped unexpectedly |
| The screen | `screen reset`, `screen page NAME`, `screen`: draw times. Ask the owner how it looks |

Only read. Trying the fan or heater needs the owner's yes for that action.

## Report

Go by `CLAUDE.md`, "What done means". Say what you saw on the live hub, with numbers, and what you couldn't check. If you aren't on the van's Wi-Fi, say it isn't
verified yet. If a fact in `docs/HUB.md` changed, or this taught you something, update it in the same commit.
