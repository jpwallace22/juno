# Fan: faster presses

Status: 2026-12-24. Step 1 done: 0.10 s. Steps 2 and 4 built and tested on the Mac, not installed yet. Step 4 came before step 3 because the delay was the bigger problem.

**Goal:** as quick as the fan allows, with no missed presses. Ten degrees on the wall screen goes from about 5 s to about 2.

| | Now | Goal |
|---|---|---|
| Wait after the last tap, wall screen | 1.5 to 2.5 s | None |
| Wait after the last tap, phone | 0.9 s | None |
| Connecting to the board first, if needed | 1.0 to 4.4 s, typically 2.2 (73 connections) | None: it stays connected |
| Each step, from the hub | About 0.29 s | 0.15 to 0.18 s |
| Seeing that the fan started | Up to about 1 s | About 0.3 s |

**The rule for "no missed presses":** a missed speed step shows in the power and is corrected. A missed temperature step can't be
seen, so the times are chosen as if nothing could be corrected.

**Every test that runs the fan waits for Justin's go, each time.**

---

## Step 1: how short can a press be held?

Today it's 0.15 s, VanTurtle's minimum. They say the fan looks at its buttons about every 0.05 s. Shorter has never been tried.

**Build (done 2026-12-24):** `fan times <hold>/<pause>... [presses]` in the Mac tool (`scripts/fan.go`), instead of `fan pause`. The board
already takes any hold time, so it needs no new firmware. It stops at the first press missed or counted twice and takes the fan
back to speed 3 with slow presses. The same command does step 3 and its 300 presses.

    go run . fan times 150/100 120/100 100/100 80/100 60/100

**Before it starts:** fan in Manual at speed 3, lid open, air out. `fan release` on the hub's console lends the board to the Mac for ten
minutes; `fan take` gives it back.

**Search:** pause kept at 0.10 s. Six steps up and six down between speeds 3 and 9, three times (36 presses, about 35 s), with the speed read
from the power after each six. Hold 0.15, 0.12, 0.10, 0.08, 0.06 s, stopping at the first that misses. About 3 minutes.

A press counted twice is as bad as one missed, so either one is a failure.

**Choose:** at least 0.05 s (one look by the fan) above the longest hold that failed. If none fail, 0.10 s: two looks.

If it can't go below 0.15 s, the other steps still stand; ten steps then take about 2.1 s instead of 1.5 to 1.8.

**Result (2026-12-24, the real fan, battery at 14.1 V):**

| Held | Each press took | Missed or doubled |
|---|---|---|
| 0.15 s | 0.240 s | 0 of 36 |
| 0.12 s | 0.209 s | 0 of 36 |
| **0.10 s (chosen)** | **0.188 s** | **0 of 36** |
| 0.08 s | 0.169 s | 0 of 36 |
| 0.06 s | 0.149 s | 0 of 36 |

None failed, so the limit wasn't found and the rule gives 0.10 s. It's proved with the pause, in step 3.

While charging, the fan draws more at the same speed (43 W at speed 9, corrected, against 40), so the tool now corrects its readings for the
battery's voltage.

## Step 2: the board's firmware

One install, everything in it tested on the Mac first.

1. **One step in advance.** The board takes the next press while the current one is still held, and starts it the moment the pause is over.
   Messages take about 0.07 s there and back, which today often makes the pause longer than it should be.
   - Faster and slower only. Everything else waits its turn, as now.
   - One at most, so a new request wins after one extra step.
   - Numbers work as now: never pressed twice, and the last one finished is always reported.
2. **Its own times for faster and slower.** On/Off stays at 0.75 s. Lid, Auto and direction stay at 0.15 s with a 0.10 s pause: they're
   toggles, and saving 0.05 s on one isn't worth any risk.
3. **Power changes reported at once,** not at the next one-second report. The sensor is read every 0.3 s.

The new board firmware still understands today's hub, so the board can be updated first.

**Built 2026-12-24,** not installed yet. Until the hub is updated (step 4) it presses with the times it uses now.

## Step 3: how short can the pause be?

This needs step 2. The earlier "0.05 s pause" test really had about 0.07 s, because the board was waiting for the next message.

**Search:** as in step 1, with the chosen hold. Pause 0.10, 0.07, 0.05, 0.03 s, stopping at the first failure. Same rule: at least 0.05 s above the
longest that failed. If none fail, 0.05 s.

**Prove the pair:** 300 presses with none missed or doubled, about 5 minutes. That rules out a miss rate above 1%; 36 presses only rule out
about 8%. Any failure: add 0.02 s to both and start the 300 again.

**Then temperature.** Same two buttons, so it should be the same, but it can't be measured by power. The fan beeps at each press, so the Mac
records ten steps and counts the beeps, five times over. Not tried yet; if the beeps can't be told apart, temperature keeps a longer pause.

## Step 4: the hub

**Built 2026-12-24,** not installed yet. It keeps today's press times (0.15 s and 0.10 s) until step 3 has proved shorter ones. With today's board it asks once
whether a step can go in advance, is told no, and carries on as before. Bug 8 in `BUGS.md` gets checked again after this.

One install, tests first, against the simulated fan (which learns the times found above, and to miss presses that are too short).

1. **Uses the board's step in advance,** with the times from step 3. It still works with an older board.
2. **Stays connected to the board,** not only while someone is watching. It has a connection of its own beside the battery, heater, phone
   and watch. It still lets go for `fan release` and updates.
3. **The wall screen sends at once.** A tap on − or + is sent as it happens. Holding still sends only the last value, but as you let go. The
   heater isn't touched.
4. **Logs how long each request took:** presses and seconds, so the result can be read from `task logs`.

What changes to the ear: tap past a number and come back, and the fan follows you, with a few more beeps.

## Step 5: phone and watch

The same rule: a tap is sent at once, a hold as you let go. Several requests can then be waiting for an answer, so the tests cover
answers arriving late and out of order. No change to how anything looks.

## Step 6: check it

- `fan stress 500` on the hub (bug 7): the connection code has changed.
- `task hub:findable`: the hub now holds one more connection all day.
- On the real fan, from the wall screen and the phone: one degree, ten degrees, speed 3 to 9, Off to Manual 9, Vent to Manual.
- A day of normal use: no restarts, no "no change", and memory as before.

**Done when:** ten degrees takes about 2 s from the last tap, and nothing was missed.

---

## Not in this plan

- **On/Off held for less.** VanTurtle says some fans need 0.75 s, and a miss costs about 10 s.
- **The lid (7 s) and reversing (5 s).** That's the fan itself.
- **Infrared.** One message sets everything, so ten degrees would take as long as one. It needs an LED the fan can see (`FAN-PLAN.md` §2).

## Who does what

| Step | Claude | Justin |
|---|---|---|
| 1 | The Mac tool, running the test | A go to run the fan |
| 2 | Board firmware and tests | `task fan:update` |
| 3 | Running the tests | A go to run the fan |
| 4 | Hub firmware and tests | `task hub:update` |
| 5 | Apps and tests | `task app:deploy` |
| 6 | Reading the logs | Using it |
