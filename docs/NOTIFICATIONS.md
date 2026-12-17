# Notifications: product requirements

Status: **agreed** (2026-12-17). Built once the paid Apple Developer Program is active.
Needs the paid Apple Developer Program (docs/HUB.md §11).

## 1. Why

The hub notices what matters (fridge warm, battery low, heater fault…), but today you only find out by
opening Juno. A problem should reach you **when it happens**, wherever you are. And only problems: a
notification you learn to ignore is worse than none.

## 2. Principles

1. **The hub decides** what's a problem and how serious. Every screen and notification uses its words.
2. **Few and worth it.** Notify only when you'd want to know now. Everything else is just a log line.
3. **One problem, one notification.** It notifies once when it starts; its recovery updates that same
   notification instead of adding another.
4. **Where things live:** what's wrong *now* is on the cards (a warning edge until it clears); what
   happened is in Notification Centre; the detail is in the logs. No separate Alerts list.

## 3. Who

**Every phone with Juno installed** gets every notification, with no limit on how many. Each Apple
Watch gets them through its paired iPhone (iOS mirrors notifications). Settings are the van's, the same
on every phone.

## 4. Every notification

Levels: **silent** (Notification Centre only), **normal** (sound and banner), **time-sensitive** (breaks
through Focus). Critical Alerts (through silent mode) are out of scope: they need Apple's special approval.
"Clears" is the same notification updated, not a new one.

| # | Notification | When | Example | Level | Clears to | Tap opens |
|---|---|---|---|---|---|---|
| 1 | Heater CO fault | The heater reports fault 14 | "Heater: fault 14, CO exceeded" | Time-sensitive | "Heater: fault cleared" | Heater |
| 2 | Heater fault | Any other new fault | "Heater: fault 5" | Time-sensitive | "Heater: fault cleared" | Heater |
| 3 | Battery critical (new) | Below 20 % | "Battery critical: 19 %" | Time-sensitive | "Battery back to 21 %" | Battery |
| 4 | Battery low | Below 25 % for 5 min | "Battery low: 24 %" | Time-sensitive | "Battery back to 30 %" | Battery |
| 5 | Fridge warm | Above 40 °F for 30 min | "Fridge warm: 42.1 °F for 30 min" | Normal | "Fridge cold again: 38 °F" | Fridge |
| 6 | Propane low | Below 15 %, at most once a day | "Propane low: 14 %" | Normal | "Propane refilled: 100 %" | Propane |
| 7 | Air bad (new) | CO2 2000 ppm or more for 10 min | "Air bad: 2140 ppm for 10 min" | Normal | "Air good again: 820 ppm" | Air |
| 8 | Battery silent | Not heard for 30 min | "Battery not heard for 30 min" | Silent | "Battery back" | Battery |
| 9 | Solar silent | Not heard for 30 min | "Solar charger not heard for 30 min" | Silent | "Solar charger back" | Solar |
| 10 | Heater silent | Not heard for 30 min | "Heater not heard for 30 min" | Silent | "Heater back" | Heater |
| 11 | Propane sensor silent | Not heard for 30 min | "Propane sensor not heard for 30 min" | Silent | "Propane sensor back" | Propane |
| 12 | Fridge sensor silent | Not heard for 30 min | "Fridge sensor not heard for 30 min" | Silent | "Fridge sensor back" | Fridge |
| 13 | Hub crashed | A restart that wasn't planned | "Hub restarted after a crash (watchdog)" | Silent | — | Hub |
| 14 | Test | The Hub sheet's test button | "Test notification from Juno" | Normal | — | Hub |
| 15 | Battery not full (new) | Hasn't reached 100 % in 3 days | "Battery hasn't been full in 3 days (best 92 %)" | Normal | "Battery full again" | Battery |
| 16 | Space Beam on long (new) | On for more than 24 hours straight | "Space Beam on for 24 h" | Normal | "Space Beam off" | Space Beam |
| 17 | Van cold (new) | Inside below 38 °F | "Van cold: 37 °F inside" | Normal | "Van warm again: 41 °F" | Heater |

New (3, 7, 15–17) means a new hub rule, so the cards show it too. Each notifies once per episode: the
battery once until it's full again, Starlink once per time it's switched on, the van once until it's
back above 40 °F. Never notified: heater on/off, planned
restarts (updates, power on).

## 5. Quiet hours

Out of scope: iOS's own notification settings (Focus, Sleep, per-app settings) handle it.

## 6. The notification

- Says what and how much in the hub's words: "Fridge warm: 42.1 °F for 30 min". If it arrives late
  (Starlink was off): "… (at 2:49 PM)".
- A tap opens Juno on that device's details.
- No action buttons (a faulting heater turns itself off).
- **App badge**: Juno's home-screen icon shows the number of notifications you haven't seen yet. Opening
  Juno on that phone clears that phone's badge; a recovery updating its notification doesn't add to it.

## 7. In the van, away, offline

- **Starlink on**, in the van or away: arrives within seconds; never twice.
- **Starlink off, then back**: a problem that started meanwhile notifies only if it's **still**
  happening (the fridge is still warm), saying when it started. One that came and went stays in the logs.
  Some future notifications may need a different rule (e.g. "the fridge averaged below 34 °F for 24
  hours" would still be worth knowing); each says so when it's added.
- **Push through the server is the primary path.** It works in the van and away, whenever Starlink is on.
- **Bluetooth is the backup, best effort**, for the van with Starlink off: Juno, kept connected to the hub
  in the background, shows the notification itself, with the same text and level. It works while Juno is
  running or in the background; not after you swipe Juno away, restart the phone, or toggle Bluetooth,
  until Juno is opened again (iOS's rules). A phone already told over Bluetooth isn't pushed the same
  problem again when Starlink comes back. Music to a Bluetooth speaker is unaffected.

## 8. Settings

A switch per notification, grouped by device (Battery, Heater, Fridge, Propane, Solar, Air, Space Beam,
Hub; van cold sits under Air), in Juno's Hub sheet and on the hub screen (bell icon), both editing the
same settings on the hub. Thresholds stay the hub's.

## 9. Also

- A **Send test notification** button in the Hub sheet.
- Every notification sent appears in the logs.
- When notifications ship, the in-app Alerts list and its unread badge are removed.
- Later, not v1: a heater Live Activity.

## 10. Done when

1. A real "fridge warm" reaches the lock screen of every phone with Juno, within 30 s, with Juno closed,
   away from the van.
2. Its recovery updates that notification; a tap opens the fridge.
3. A time-sensitive one sounds through a Focus mode; a silent one goes straight to Notification Centre.
4. After an hour with Starlink off: a problem still happening notifies, saying when it started; one that
   came and went doesn't.
5. In the van with Starlink off, a problem notifies over Bluetooth, and doesn't again when Starlink returns.
6. The test button works end to end.
7. Two notifications put "2" on Juno's icon; opening Juno on one phone clears that phone's badge only.
