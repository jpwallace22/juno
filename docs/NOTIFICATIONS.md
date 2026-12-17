# Notifications: product requirements

Status: **draft for review** (2026-12-17). Nothing is built. Decisions marked **[decide]** need the
owner's answer; everything else is a proposal to confirm or change. Builds on docs/HUB.md §11 (push is
Juno's own, through Apple's push service, with the paid Apple Developer Program).

## 1. Why

The hub already notices what matters (fridge warm, battery low, heater fault…) and Juno lists it, but
only when Juno is opened. A problem should reach you **when it happens**, wherever you are: in the van,
at a café, asleep. And only problems: a notification you learn to ignore is worse than none.

## 2. Principles

1. **The hub is the source.** The hub decides what is an alert and how serious (its rules, its
   thresholds). The server only delivers; the app only shows. No second set of rules anywhere.
2. **Few and worth it.** Notify when you'd want to act or know now. Routine changes (heater on/off, a
   planned restart) stay in the Alerts list only.
3. **One alert, one notification.** A problem notifies once when it starts. Its recovery updates that
   same notification instead of adding another.
4. **Same as everywhere.** Notification text uses the hub's words and numbers, as on every screen.
5. **Free to run, no third parties.** Apple's push service through the Juno server, nothing else.

## 3. Who and where

- One person (the owner), on iPhone and Apple Watch. The watch gets each notification by iOS's normal
  mirroring of iPhone notifications, buttons included: no watch-specific work.
- **[decide] More people later?** (e.g. a partner's phone). Proposed: design for several devices, build
  for one owner, no per-person settings in v1.

## 4. Which alerts notify, and how loudly

iOS interruption levels: **passive** (silent, lands in Notification Centre), **active** (sound and
banner, the normal kind), **time-sensitive** (breaks through Focus and the scheduled summary). Critical
Alerts (through silent mode) need Apple's special entitlement: out of scope (HUB.md §11).

| Hub alert (rule) | When the hub raises it today | Notify? | Level | When it clears |
|---|---|---|---|---|
| Heater fault 14: CO exceeded (`heater-fault`, urgent) | The heater reports fault 14 | **Yes** | **Time-sensitive** | "Heater fault cleared" updates it |
| Heater fault, any other (`heater-fault`, warning) | A new fault code | **Yes** | Active | Updated when cleared |
| Battery low (`battery-low`) | Below 25 % for 5 min (clears at 30 %) | **Yes** | Active | Updated: "Battery back to 31 %" |
| Fridge warm (`fridge-warm`) | Above 40 °F for 30 min (clears at 38 °F) | **Yes** | Active | Updated when it's cold again |
| Propane low (`propane-low`) | Below 15 %, again each day while low | **Yes**, once a day at most | Passive **[decide: or active]** | Cleared at the next refill |
| Device silent (`silent-battery`, `-solar`, `-heater`, `-propane`, `-fridge`) | Not heard for 30 min | **Yes** | Passive | Updated: "Fridge sensor back" |
| Device back (same rules) | Heard again | No (updates the silent one) | — | — |
| Hub restarted, planned (software, update, power on) | Each restart | No | — | — |
| Hub restarted, unplanned (crash, watchdog, brownout) | Each one | **Yes** | Passive | — |
| Heater on / off (`heater-on`, `heater-off`) | Each change | No (you did it) **[decide: notify if changed while you're away?]** | — | — |

Candidates the hub doesn't raise yet (each would be a new hub rule, so the screen and the Alerts list
get it too):

| Candidate | Proposed trigger | Notify? | Level |
|---|---|---|---|
| **[decide] Air bad** | CO2 "Bad" (2000 ppm and up) for 10 min | Yes | Active (it matters most while you sleep) |
| **[decide] Battery critical** | Below 20 % (the screens' red) | Yes | Time-sensitive |
| **[decide] Hub unreachable** (raised by the server, the one thing the hub can't report itself) | The hub hasn't reached the server for 2 h | Off by default (Starlink off is normal); opt-in | Passive |

## 5. Quiet hours

- **[decide] Do you want quiet hours?** Proposed: yes, **10 PM–7 AM** by the hub's clock (van time).
- During quiet hours, **active** notifications arrive as **passive** (no sound), except fridge warm and
  battery low **[decide]**, which you'd likely want to wake you; **time-sensitive** ones always sound.
- iOS Focus and Sleep modes still apply on top, as for any app.

## 6. What a notification says, and what a tap does

- **Title** the device, **body** the hub's text with its time if it's late: "Fridge warm: 42.1 °F for
  30 min". If it reached you more than 10 minutes after it happened (Starlink was off): "… (at 2:49 PM)".
- **Tap** opens Juno at that device's detail: fridge → Fridge sheet, battery → Battery, heater → Heater
  controls, propane → Propane, a silent device → its sheet, a hub restart → the Hub sheet.
- **Action buttons** (long-press, and on the watch): heater faults get **Turn heater off**. Nothing else
  in v1 **[decide: any other actions you want?]**.
- **Badge** on the Juno icon: the count of unread alerts, the same number as the Hub pill.

## 7. In the van, away, and offline

| Situation | What happens |
|---|---|
| **Away, van online** (Starlink on) | Hub → server → Apple → phone, within seconds. |
| **In the van, Starlink on** | Exactly the same path. Being near the hub over Bluetooth changes nothing (no doubles). |
| **Van offline** (Starlink off) | No push is possible. Alerts wait on the hub and are sent when it reconnects; each says when it happened. **[decide]** Alerts older than 6 h by then: Alerts list only, no notification (proposed: yes, except time-sensitive ones). |
| **Phone offline** | Apple holds the latest notification per alert and delivers it when the phone is back (its normal behaviour). |
| **In the van, Starlink off, phone near the hub** | v1: nothing (the Alerts list catches up when you open Juno). Later option: Juno, woken in the background by the hub's Bluetooth, shows a local notification (HUB-FIRST phase 7). **[decide: needed in v1?]** |

## 8. Read state

- Opening a notification, or the Alerts list, marks alerts read: the same "read up to" the hub already
  keeps (its settings), so phone, watch and badge agree.
- Clearing the Alerts list clears delivered notifications too.
- A recovery updates its alert's notification (same notification, new text) and doesn't count as a new
  unread alert.

## 9. Settings (in Juno, stored on the hub)

- One switch per alert row in §4 (on/off) with the level shown, defaults as in §4.
- Quiet hours on/off and times.
- Stored in the hub's settings (the hub is the source), edited from Juno like the propane settings.
- Thresholds (25 %, 40 °F…) aren't settings here: they're the hub's rules, unchanged.

## 10. Reliability and visibility

- The server logs every notification it sends and Apple's answer (`task logs`): sent, delivered to
  Apple, failed and why.
- Devices Apple says are gone (app deleted, token expired) are dropped automatically.
- A **Send test notification** button in the Hub sheet, for checking the whole path on demand.
- No notification is ever sent twice for the same alert (the hub's alert id per boot is the key).

## 11. Out of scope for v1

Critical Alerts; a heater Live Activity (HUB.md §11 mentions it: a later step); notifications on the
hub's own screen; SMS or email; per-person settings; Android.

## 12. Done when

1. A real "fridge warm" reaches the lock screen within 30 s with Juno closed, away from the van.
2. Its recovery updates that notification instead of adding one.
3. A tap opens the Fridge sheet; the badge and Hub pill agree on the unread count.
4. Quiet hours hold back an active alert's sound; a time-sensitive one still sounds.
5. With Starlink off for an hour, a queued alert arrives when it's back, saying when it happened.
6. "Turn heater off" from a heater-fault notification works from the lock screen and the watch.
7. Every send is in `task logs`; the test button works end to end.

## 13. Decisions needed

1. Propane low: passive or active?
2. Heater on/off: notify when it changes while you're away from the van?
3. New hub rules: air bad, battery critical, hub unreachable (server-side, opt-in)? Which ones?
4. Quiet hours: wanted? Times? Which alerts still sound during them?
5. Late alerts: skip notifying for ones over 6 h old (except time-sensitive)?
6. Offline in the van: local notifications over Bluetooth in v1, or later?
7. Any notification action besides "Turn heater off"?
8. Design for more than one person's phone?
