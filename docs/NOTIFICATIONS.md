# Notifications

The hub decides what's wrong and words it. The server pushes it to every phone with Juno, and the watch gets it from the phone. The one exception is
[a press Siri made](#a-press-siri-made).

- **Few, and worth it.** Only what you'd want to know now. Everything else is a log line.
- **One problem, one notification.** Its recovery quietly updates the same one.
- **What's wrong now is on the cards.** There's no list of alerts in Juno.

## The list

It's `firmware/lib/core/src/problem_catalog.cpp`, one entry each. The hub checks them every 5 s, online or not.

| Key | When | Level | Clears |
|---|---|---|---|
| `battery-critical` | Below 20 % for 1 min | Time-sensitive | 22 % |
| `battery-low` | Below 25 % for 5 min | Time-sensitive | 30 % |
| `battery-not-full` | Not 100 % in 3 days | Normal | At 100 % |
| `heater-co` | Heater fault 14, CO | Time-sensitive | Fault gone |
| `heater-fault` | Any other heater fault | Time-sensitive | Fault gone |
| `fridge-warm` | Above 40 °F for 30 min | Normal | 38 °F |
| `propane-low` | Below 15 % for 1 min. Again each day | Normal | 20 % |
| `air-bad` | CO₂ at 2,000 ppm for 10 min | Normal | 1,800 ppm |
| `van-cold` | Below 38 °F inside for 10 min | Normal | 40 °F |
| `starlink-on-long` | Space Beam on for 24 h | Normal | Switched off |
| `starlink-sign-in` | Starlink no longer takes the hub's sign-in ([`HUB.md`](HUB.md#data-usage)) | Normal | A new sign-in works |
| `hub-crash` | A restart nobody asked for | Silent | — |
| `silent-battery`, `silent-heater`, `silent-fan`, `silent-fridge`, `silent-propane`, `silent-solar` | Not heard for 30 min | Silent | Heard again |

**Levels:** silent goes to Notification Centre only, normal makes a sound and a banner, time-sensitive breaks through Focus.
Quiet hours are left to iOS.

## How one gets to you

```mermaid
flowchart LR
  C[The hub's check] --> P[Problem starts]
  P -->|Space Beam on| S[Server]
  S --> A[Apple] --> PH[Every phone]
  P -->|off, phone in range| B[Bluetooth] --> PH1[That phone shows it itself]
  PH1 -->|told| S
  P -->|off, nobody near| Q[Kept on the hub] -->|back online| S
```

- **A problem keeps one id** from start to end (`<hub start>.<episode>`), and one Apple collapse id, so its end replaces the original.
- **A restart or a power cut ends nothing.** What's on is saved in the hub's flash. It stays on until its own device says otherwise: a check with
  nothing to go by yet leaves it as it was.
- **The hub sends the whole list** of what's on, and what's over until the server says it has it
  ([`problemsNow`](MESSAGES.md#hub-to-server)). So a lost message fixes itself.
- **One delivery for each problem and phone:** the latest thing that phone should be shown. It's kept until Apple takes it, and tried again
  after 30 s, 1, 2, 5 and then every 15 min. If the problem ends first, a phone that never got it hears nothing.
- **Never twice.** The server remembers which phones were told about each problem, over Bluetooth too. If Apple doesn't answer, the phone may have it: it's sent again under the same collapse id, and its
  end is sent too.
- **The end of a problem,** or word of a crash, is given up on after a day.
- **After being offline,** only what's still wrong is sent, with when it started if that was over 10 min ago. What came and went is
  only in the logs.
- **Over Bluetooth** is best effort. It works while Juno is running or in the background, and iOS launches Juno again
  for it if it had closed it. Not after Juno's been swiped away.
- **The badge** counts what a phone hasn't seen. Opening Juno clears that phone's.
- **Tapping** opens that device.

Each has a switch, in Juno's Hub sheet and in the hub's Settings. They're the hub's `notify` setting, the same on every phone. A
problem that's switched off still shows on its card.

## A press Siri made

Siri has stopped talking by the time Ram answers about the engine or the locks, so if it didn't work the server says so. It carried the press out, and the hub has no part in it.

- **Only if it failed or nobody can tell,** and only to the phone that asked. One that worked says nothing, and neither does a tap.
- **Its words** are in `server/src/lock.ts`: "The engine didn't start: Ram is down", "No answer from the van. The engine may have started".
- **Time-sensitive,** key `van-press`. The rest is as above: kept until Apple takes it, never twice, given up on after a day. It isn't in the hub's catalogue, so it has no switch.
- **A server restart in the middle** counts as no answer. The server looks for such presses 2 min after each one, so nobody has to ask.

## Adding or changing one

One entry in the catalogue: key, words, level, what a tap opens, and a check built from the ready-made ones in `problems.h`
(`threshold`, `silentFor`, `whenever`, `once`). The server and the apps know none by name, so nothing else changes. Never
reuse or rename a key: the switches depend on it. Test it in `firmware/test/test_problems`, and add it to the list above.

## Trying one

On the hub's console, `problem raise KEY` sends the real thing in its real words, `problem clear KEY` ends it, and
`problem release KEY` gives it back to its check. `problem kinds` lists the keys. Sends and Apple's answers are in `task logs`.

The server needs `APNS_KEY`, `APNS_KEY_ID`, `APNS_TEAM_ID` and `APNS_TOPIC` as secrets. Apple takes only HTTP/2, which a deployed Worker
speaks and `task server:dev` doesn't.
