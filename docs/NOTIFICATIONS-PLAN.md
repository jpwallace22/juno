# Notifications: technical plan

How [NOTIFICATIONS.md](NOTIFICATIONS.md) (the PRD) gets built. Draft for review, 2026-12-17. No code here.

Settled already: a Worker can send to Apple's push service (HUB.md build notes, 2026-12-17); the
Bluetooth backup is possible with iOS's limits (PRD §7). One phone uses the Bluetooth backup, which the
hub's current two Juno connections (phone and watch) already allow.

## 0. Built to grow

More devices, services and notifications are coming, and existing ones will change. So:

- **A notification is one entry in the hub's problem catalogue:** its key, title, level, what a tap
  opens, its offline rule, a reminder interval if any, and its detector. Detectors are assembled from
  shared building blocks ("above X for Y minutes, clears below Z", "not heard for N minutes", "true in
  the history for the last N hours", "once"), so most new notifications are a single entry.
- **The server and the app know no notification by name.** The server carries what the hub sends
  (title, text, level, tap target) and keys its ledger, badge and settings by the problem's key. The app
  opens the tap target and builds its switches from the catalogue the hub publishes. A new notification
  is a hub change only.
- **A new device or service** adds its readings to the hub's state and its problems to the catalogue;
  nothing downstream changes.
- Editing a notification (a threshold, a level, its words) is editing its entry.

## 1. Hub: problems

The core change. Today the hub's rules emit one-off events. Notifications need **problems**: something
that starts, is still happening, and clears.

- **One problem per kind** (fridge warm, battery low, a device silent…), each either active or not, with
  when it started, its level and its text. Starting or clearing is a change the hub reports.
- **An episode** is one start-to-clear of a problem, named by the kind and the minute it started. That
  name is what keeps everything else straight: the same notification updated when it clears, never
  twice, the badge counting it once.
- **The hub owns everything about a problem:** its thresholds, its level (time-sensitive, normal,
  silent: PRD §4) and its words. The server and the app only carry and show them.
- **The five new rules** (battery critical, air bad, battery not full in 3 days, Starlink on for 24 h,
  van cold) are problems from the start. "Not full in 3 days" reads the hub's history (which survives
  restarts) and only counts once there are 3 days of it.
- **The switches** (PRD §8) live in the hub's settings: a problem that's switched off still shows on the
  cards, it just doesn't notify.
- **After a restart** the hub doesn't remember open problems; they're found again by the rules (a fridge
  still warm starts again). The server recognises a repeat and doesn't notify twice.
- The rules engine and the alert events stay for the logs; the problem tracking sits beside them, in
  the hub's tested core.

## 2. Hub to server, and offline

- The hub sends each problem change to the server (started, cleared), queued while Starlink is off like
  events are today.
- **Offline catch-up rule:** when it reconnects, only problems **still active** are sent as started; an
  episode that started and cleared while offline goes to the logs only. A future problem can opt into a
  different rule (PRD §7).
- Additive: the old hub never sends problems.

## 3. Server: delivery

- **Phones:** each install of Juno registers its push token and an install id. Every registered phone
  gets every notification. Phones Apple reports as gone are dropped.
- **Sending:** to Apple's push service over HTTP/2, signed with the account's key (kept as a Cloudflare
  secret, never in the repo). Each episode is one notification: its clear is sent with the same Apple
  "collapse" id, silently, so it updates the original. Level and tap target come from the hub.
- **Never twice:** the server keeps, per episode, which phones were told. A repeat after a hub restart,
  or a phone already told over Bluetooth (§5), is skipped.
- **Badge:** the server counts, per phone, notifications that phone hasn't seen and sends the count with
  each push; Juno reports "seen" when opened on that phone, which resets that phone's count only.
- **Test button:** an endpoint that sends a test notification to every phone.
- Every send and Apple's answer go to the logs (`task logs`).

## 4. App

- Ask permission, register for push, send the token and install id to the server; refresh them when
  iOS changes the token.
- A tap opens the device's details. Opening Juno reports "seen" (resets this phone's badge).
- The Alerts list, the unread count on the Hub pill and their read-state settings are removed in the
  same change (the hub ignores the old settings fields).
- Settings sheet: a switch per notification (PRD §8), saved to the hub's settings.

## 5. Bluetooth backup

- Juno keeps its Bluetooth link to the hub in the background (background Bluetooth mode, with iOS state
  restoration), but stops the 5-second snapshots while backgrounded so the hub and phone stay quiet.
- The hub sends problem changes to the signed-in phone over Bluetooth; Juno shows them as local
  notifications with the same episode name, text and level, then tells the hub it did. The hub passes
  "told over Bluetooth" on to the server, which skips that phone when Starlink returns.
- Only while Juno is running or in the background (PRD §7).

## 6. Testing, on demand

- **Hub, on the Mac:** the problem tracking in simulated time: starting, still happening, clearing,
  restarts, the offline catch-up rule, each new rule (including 3 days of history). No waiting.
- **Hub, console:** `problem raise <kind>` and `problem clear <kind>` push a real problem through the
  real path (server, Apple, phone) on demand.
- **Server, in the Workers runtime:** registration, the episode ledger (never twice), badges, dropping
  dead phones, the catch-up rule, against a fake Apple endpoint; the real one only from a deployed
  Worker.
- **App:** the simulator for local notifications and taps; a real phone for push.
- Each stage ends with its check from the PRD's "Done when".

## 7. Build order

1. Hub problems, the new rules, the console hooks, tests. No paid account needed.
2. Server phones, sender, ledger, badge, test endpoint, tests (fake Apple). No paid account needed.
3. App: registration, taps, badge, settings, Alerts list removed. Needs the paid account to test.
4. Bluetooth backup.
5. End to end on the real devices: the PRD's "Done when", one by one.

Each stage is committed and on the hub (or deployed) before the next. Hub↔server changes are additive.

## Status (2026-12-17)

Stages 1–4 built and tested on the Mac (hub native tests, server tests against a fake Apple, JunoKit,
the app builds); nothing installed or deployed yet. To switch it on, with the paid account and the Mac
on the van Wi-Fi:

1. App: add the push capability (`aps-environment`) and Time Sensitive Notifications in project.yml.
2. Apple: create the push key; Worker secrets `APNS_KEY` (the .p8), `APNS_KEY_ID`, `APNS_TEAM_ID`,
   `APNS_TOPIC` (`com.justinwallace.juno`).
3. Deploy the server, update the hub, deploy the app; tap Allow on the phone.
4. The PRD's "Done when", one by one (console `problem raise <key>` drives each).

Known gap: the badge counts pushes on the server and Bluetooth-shown ones on the phone separately;
both reset when Juno opens.

## 8. Still to confirm while building

- Whether the time-sensitive level needs anything beyond the paid account's capability.
- Apple's sandbox vs production push host per build (Xcode installs use sandbox).
