# Notifications: product requirements

Status: **draft for review** (2026-12-17). Decisions marked **[decide]** need the owner's answer.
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
Watch gets them through its paired iPhone (iOS mirrors notifications, buttons included). Settings are
the van's, shared by every phone.

## 4. Every notification

Levels: **silent** (Notification Centre only), **normal** (sound and banner), **time-sensitive** (breaks
through Focus). Critical Alerts (through silent mode) are out of scope: they need Apple's special
approval. "Clears" is the same notification updated, not a new one.

| # | Notification | Example | Level | Clears (updates it to) | Tap opens |
|---|---|---|---|---|---|
| 1 | Heater CO fault | "Heater: fault 14, CO exceeded" | **Time-sensitive** | "Heater: fault cleared" | Heater |
| 2 | Heater fault | "Heater: fault 5" | Normal | "Heater: fault cleared" | Heater |
| 3 | Battery low | "Battery low: 24 %" (below 25 % for 5 min) | Normal | "Battery back to 30 %" | Battery |
| 4 | Fridge warm | "Fridge warm: 42.1 °F for 30 min" (above 40 °F) | Normal | "Fridge cold again: 38 °F" | Fridge |
| 5 | Propane low | "Propane low: 14 %" (below 15 %, at most once a day) | Silent **[decide: or normal]** | "Propane refilled: 100 %" | Propane |
| 6 | Battery silent | "Battery not heard for 30 min" | Silent | "Battery back" | Battery |
| 7 | Solar silent | "Solar charger not heard for 30 min" | Silent | "Solar charger back" | Solar |
| 8 | Heater silent | "Heater not heard for 30 min" | Silent | "Heater back" | Heater |
| 9 | Propane sensor silent | "Propane sensor not heard for 30 min" | Silent | "Propane sensor back" | Propane |
| 10 | Fridge sensor silent | "Fridge sensor not heard for 30 min" | Silent | "Fridge sensor back" | Fridge |
| 11 | Hub crashed | "Hub restarted after a crash (watchdog)" | Silent | — | Hub |
| 12 | Test | "Test notification from Juno" (the Hub sheet's button) | Normal | — | Hub |

**[decide]** Proposed additions (each a new hub rule, so the cards show it too):

| # | Notification | Example | Level | Clears | Tap opens |
|---|---|---|---|---|---|
| 13 | Air bad | "Air bad: 2140 ppm for 10 min" (CO2 2000+) | Normal | "Air good again: 820 ppm" | Air |
| 14 | Battery critical | "Battery critical: 19 %" (below 20 %) | Time-sensitive | "Battery back to 21 %" | Battery |
| 15 | Hub unreachable (opt-in) | "Hub offline for 2 h" | Silent | "Hub back online" | Hub |
| 16 | Heater changed while you're away | "Heater turned off" | Silent | — | Heater |

Never notified: heater on/off from your own taps, planned restarts (updates, power on).

## 5. Quiet hours

**[decide]** Wanted? Proposed 10 PM–7 AM, van time: normal notifications arrive silently, except fridge
warm and battery low **[decide]**; time-sensitive always sounds.

## 6. The notification

- Says what and how much in the hub's words: "Fridge warm: 42.1 °F for 30 min". If it arrives late
  (Starlink was off): "… (at 2:49 PM)".
- A tap opens Juno on that device's details.
- Heater faults have a **Turn heater off** button (lock screen and watch). **[decide]** Any others?
- **[decide]** No red number on Juno's app icon (the cards already show what's wrong now).

## 7. In the van, away, offline

- **Starlink on**, in the van or away: arrives within seconds; never twice.
- **Starlink off**: can't arrive until it's back, then says when it happened. **[decide]** Over 6 h late:
  skip it (except time-sensitive)?
- **[decide]** In the van with Starlink off: Juno could show it from the hub over Bluetooth. Now or later?

## 8. Settings

A switch per notification in §4, and quiet hours: the van's settings, the same on every phone.
Thresholds stay the hub's.

## 9. Also

- A **Send test notification** button in the Hub sheet.
- Every notification sent appears in the logs.
- When notifications ship, the in-app Alerts list and its unread badge are removed.
- Later, not v1: a heater Live Activity.

## 10. Done when

1. A real "fridge warm" reaches the lock screen of every phone with Juno, within 30 s, with Juno closed,
   away from the van.
2. Its recovery updates that notification; a tap opens the fridge.
3. Quiet hours hush a normal one; a time-sensitive one still sounds.
4. After an hour with Starlink off, a queued problem arrives saying when it happened.
5. "Turn heater off" works from the lock screen and the watch.
6. The test button works end to end.
