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

The owner, on iPhone and Apple Watch (the watch mirrors iPhone notifications, buttons included).
**[decide]** Plan for a second person's phone later?

## 4. What notifies, and how loudly

Levels: **silent** (Notification Centre only), **normal** (sound and banner), **time-sensitive** (breaks
through Focus). Critical Alerts (through silent mode) are out of scope: they need Apple's special approval.

| Problem | When | Level |
|---|---|---|
| Heater fault 14 (CO) | The heater reports it | **Time-sensitive** |
| Other heater faults | A new fault | Normal |
| Battery low | Below 25 % for 5 min | Normal |
| Fridge warm | Above 40 °F for 30 min | Normal |
| Propane low | Below 15 %, at most once a day | Silent **[decide: or normal]** |
| A device silent | Not heard for 30 min | Silent |
| Hub crashed (not a planned restart) | Each time | Silent |

Not notified: heater on/off, planned restarts, devices coming back (recoveries update their original
notification instead). **[decide]** Heater on/off while you're away from the van?

**[decide]** New problems worth adding: air bad (CO2 2000+ for 10 min), battery critical (below 20 %),
hub unreachable for 2 h (opt-in; Starlink off is normal).

## 5. Quiet hours

**[decide]** Wanted? Proposed 10 PM–7 AM, van time: normal notifications arrive silently, except fridge
warm and battery low **[decide]**; time-sensitive always sounds.

## 6. The notification

- Says what and how much in the hub's words: "Fridge warm: 42.1 °F for 30 min". If it arrives late
  (Starlink was off): "… (at 2:49 PM)".
- A tap opens Juno on that device's details.
- Heater faults have a **Turn heater off** button (lock screen and watch). **[decide]** Any others?
- No app badge (the cards show what's wrong now) **[decide]**.

## 7. In the van, away, offline

- **Starlink on**, in the van or away: arrives within seconds; never twice.
- **Starlink off**: can't arrive until it's back, then says when it happened. **[decide]** Over 6 h late:
  skip it (except time-sensitive)?
- **[decide]** In the van with Starlink off: Juno could show it from the hub over Bluetooth. Now or later?

## 8. Settings

A switch per problem in §4, and quiet hours. Thresholds stay the hub's.

## 9. Also

- A **Send test notification** button in the Hub sheet.
- Every notification sent appears in the logs.
- When notifications ship, the in-app Alerts list and its unread badge are removed.
- Later, not v1: a heater Live Activity.

## 10. Done when

1. A real "fridge warm" reaches the lock screen within 30 s with Juno closed, away from the van.
2. Its recovery updates that notification; a tap opens the fridge.
3. Quiet hours hush a normal one; a time-sensitive one still sounds.
4. After an hour with Starlink off, a queued problem arrives saying when it happened.
5. "Turn heater off" works from the lock screen and the watch.
6. The test button works end to end.
