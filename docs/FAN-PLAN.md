# Roof fan: plan

Status: **features, screens and behaviour and firmware plan settled 2026-12-23. Building: steps 1 to 4 of 6 done (section 4).** 

| Stage | What it settles | Status |
|---|---|---|
| 1. Features | What the fan does in Juno | **Settled 2026-12-23** |
| 2. Screens | Hub, phone and watch mockups: "Roof fan" on [the design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-MainFan) | **Settled 2026-12-23** |
| 3. Behaviour | What every tap, failure and offline case does (section 3) | **Settled 2026-12-23** |
| 4. Firmware | The fan board, then the hub, server and apps (section 4) | **Settled 2026-12-23**, being built |

**The fan:** MaxxAir MaxxFan Deluxe 7500K. Motorized lid, 10 speeds, air in or out, its own thermostat, a
keypad and an infrared remote.

---

## 1. What you can do

One fan screen shows the **modes and every control together**. Nothing is tucked inside a mode.

### Modes

| Mode | Fan | Lid | Air |
|---|---|---|---|
| **Off** | Stopped | Closed | |
| **Vent** | Stopped | Open | |
| **Auto** | The fan decides | The fan decides | Out to start with |
| **Manual** | Running at your speed | Open to start with | Out to start with |

You can go straight from any mode to any other.

### Controls

| Control | What it does | Works in |
|---|---|---|
| **Speed** | A slider, 1–10 | Manual. Moving it in Off or Vent starts Manual at that speed. In Auto it's gray and locked, and shows the speed the fan is really running at |
| **Air out / in** | Reverses the fan, with a pause of about 5 seconds | Auto and Manual |
| **Lid** | Opens or closes it, about 7 seconds | Manual. In Off and Vent the mode itself moves the lid, and in Auto the fan does, so there the buttons are dimmed and only show where it is |
| **Set temperature** | What Auto aims for, 29–99°F | Auto |
| **Timer** | Turns the fan off and closes the lid when time runs out | Manual only |

- To open or close the lid with the fan stopped, tap Vent or Off.
- Closing the lid in Manual keeps the fan running to move air around inside. Air then only blows down into
  the van, so air out / in has no effect until the lid opens.
- **Auto** uses the fan's own thermostat: it opens the lid and speeds up as the van warms, then stops and
  closes the lid once it's cool.
- **Timer:** shows the time left everywhere the fan is shown. Changing the speed, air or lid keeps it
  running; leaving Manual cancels it. The hub runs it and keeps it through a restart.

### Also

- **Live power draw** in watts.
- **24-hour graph** of the fan's speed, recorded from day one.
- **Control from anywhere the heater can be controlled:** the hub, the phone and the watch in the van, and
  the phone from away while Space Beam is on.
- **"Fan not heard"**, a silent notification like the other devices have.

| | Hub | Phone | Watch |
|---|---|---|---|
| Modes and all controls | Yes | Yes | Yes |
| Power draw and graph | Yes | Yes | No |

**Not in the first version:** automations, such as running the fan when CO₂ is high.

### Beeping

The fan beeps at every button press, and there's no setting to stop it. The port is wired straight to the
fan's own keypad, so the fan can't tell our presses from a finger. Over this port, speed and temperature
can only be stepped: one press, and one beep, per step.

What Juno does to keep it down: it waits until you let go of the slider, then presses only the difference.
70°F to 72°F is two beeps. Going back to 78°F to count from there only happens the first time and in Resync.

| To get rid of the beeps | Result |
|---|---|
| **Quiet the buzzer on the fan's circuit board.** One owner filled it with hot glue and reports it almost silent. The fan has to come down to plug in the Ethernet cable anyway | Almost silent. Also quiets the fan's own warning beeps, such as for low voltage |
| **Infrared, later** | Sets speed and temperature outright: probably one beep per change, not one per step |

---

## 2. How Juno controls the fan and knows its state

**The hub is the source.** It holds everything Juno knows about the fan: mode, speed, lid, air direction,
set temperature and timer. The phone, watch and server ask the hub for changes and show what it says. The
fan board decides nothing: it presses the buttons the hub asks for and reports what it measures (power
draw and the Auto light), like the heater and battery report theirs.

The board plugs into the fan's wall-panel port over Ethernet and presses its buttons: on/off, faster,
slower, in/out, Auto, and open/close (faster and slower together). Most are toggles, so Juno keeps track
of the state. Three things keep that honest:

- **Power draw is measured.** It shows whether the fan is running and, after a one-minute calibration, at
  what speed.
- **The fan's Auto light is read** directly over the cable.
- **The fan has known reset points** (its manual): holding Auto for 3 seconds sets the thermostat to
  exactly 78°F; On opens the lid and Off closes it; entering Auto switches to air out.

| | How it's set | How Juno knows |
|---|---|---|
| On/off | One press | **Measured** |
| Speed | One press per step | **Measured** |
| Auto on/off | One press on; Off leaves Auto | **Measured** |
| Set temperature | Hold Auto (78°F), then one press per degree. After that, only the difference | **Known exactly** after Juno sets it |
| Lid | Open/close press | **Known** each time the fan starts or stops in manual; **counted** when moved on its own |
| Direction | In/out press | **Known** on entering Auto; otherwise **counted** |

**When it can be wrong:** only if someone moves the lid, reverses the air or changes the temperature from
the keypad or original remote. Juno assumes it's the only controller (decided 2026-12-23).

**Putting it right:** a **Resync** action takes the fan through its reset points and back to what Juno
shows. It runs the fan briefly, so it only happens when asked for.

**To be tested on the fan:** whether the lid motor (about 7 s) and the 2-second pause when reversing show
in the power draw. If they do, Juno would also notice lid and direction changes it didn't make. Also:
that air out stays selected after leaving Auto. (Open/close through this port is documented for the 7500K.)

**A way to measure direction, if ever needed:** the two wires to the fan motor show it. One carries full
voltage and the other varies with speed, and they swap when the air reverses. That means wiring into the
fan itself, so it isn't planned.

### Room for infrared later (possible, not planned)

The fan's remote sends the complete state in every message, so an infrared LED on the board would set the
lid, direction and temperature outright, with no counting or stepping. To keep that open:

- The phone, watch and server always ask the hub for a **state** ("lid open, speed 6"), never a button
  press. Adding infrared would change the hub and the board, not the apps or the server.
- One spare pin on the board stays free for the LED.

---

## 3. Behaviour

Same rules as the heater wherever the heater has one.

### Every tap

1. The screen shows what you asked for at once, and the hub is asked for it.
2. The hub has the board press the buttons, then checks what can be measured.
3. The hub's answer decides what stays on screen. If the fan didn't do it, the screen goes back to what the
   fan is really doing, with a short reason, as on the heater.

- **Slider:** sent when you let go. **−/+:** on the hub each tap is sent at once (since 2026-12-24); elsewhere once you stop tapping (0.9 s on the
  phone, as for the heater).
- **Tapping again before it's finished:** the latest request wins. The press in progress completes, then the
  hub goes straight to the newest request and skips anything in between.
- **Two people at once:** the same, whichever screen each is on. Every screen then shows the result.
- **Tapping the mode you're already in** does nothing.

### Changing mode

| To | What the fan does | What you get |
|---|---|---|
| **Off** | Stops and closes the lid | |
| **Vent** | Stops, then opens the lid. Stopping the fan starts the lid closing, so the hub presses the lid button right after and it turns round | |
| **Auto** | Enters its thermostat mode. If the van is already cool it waits with the lid closed ("Standby") | Your last set temperature, air out |
| **Manual** | Starts and opens the lid, then steps to the speed. From Auto it has to stop first; it is started again right after, before the lid has closed | The last speed you used, air out, lid open, no timer |

The lid takes about 7 seconds each way. Turned round right after a stop, it is open again in about 2.

A speed or temperature press takes about a quarter of a second: held 0.15 s, then a 0.10 s pause. On the real
fan, no press was missed in 36 at that pause, nor at about 0.07 s. Making it quicker: `FAN-SPEED-PLAN.md`.

### Timer

- **Steps:** − and + go to the next multiple of 5 minutes from the time left: with 37 minutes left, 35 or 40.
  Up to 4 hours; below 5 is Off.
- **Holding − or +** (every one on the hub, phone and watch, the heater's too): after 0.4 s it repeats, 8 a second. After
  2 s the timer goes 15 minutes at a time and temperatures 12 a second. Speed and gear go 5 a second. Only
  the last value is sent, once you let go. The heater's stops at 40 and 99 °F, the ends of what it takes; a tap goes on. Sliding off, or a change of mode, stops it.
- At zero the hub turns the fan off, exactly like tapping Off. If the board doesn't answer, the hub keeps
  trying until the fan is off, and every screen keeps showing it as running until then.
- If the timer runs out while the hub is restarting, the fan goes off as soon as the hub is back.

### When something goes wrong

| What happens | What Juno does | What you see |
|---|---|---|
| The fan didn't start, stop, change speed or enter Auto (all measured) | Tries once more | If it still didn't: the real state, and "no change" |
| A lid press with the fan stopped does nothing (its motor's draw isn't seen) | Presses once more, then stops trying | "No change", and the lid as it was |
| A lid press with the fan running, or an air or temperature press, can't be confirmed (not measured) | Never presses twice, because a second press could undo the first | What was asked for. Resync puts it right |
| The board doesn't answer | Doesn't queue the request, so nothing moves later by surprise | The last state, and "fan not responding" |
| The board isn't heard for 30 minutes | Silent notification, like the other devices | Its last state, faded, with its age |
| You're away and Space Beam is off | Nothing is sent | "Van offline", as for the heater |
| The hub restarts | Remembers mode, lid, air, set temperature and timer, then checks them against what's measured. It presses nothing | The fan carries on |
| The board restarts | The board remembers nothing. It measures again, and the hub still knows the rest | Nothing, or a few seconds' wait |
| The fan loses power | It comes back stopped with the lid where it was, and its thermostat back at 78°F. Juno leaves it stopped, and puts your set temperature back the next time you use Auto | Vent if the lid was open, Off if it was closed |

### Someone uses the keypad

| They | Juno |
|---|---|
| Start or stop the fan, change its speed, or turn on Auto | Sees it and shows it. If they stop the fan, the timer is cancelled |
| Move the lid with the fan off | Sees the lid's motor | Vent or Off, about 8 seconds later |
| Move the lid with the fan running, reverse the air, or change the temperature | Can't see it. Starting or stopping the fan puts the lid right, entering Auto puts the air right, and Resync puts everything right. Until then, going between Vent and Off would move the lid the wrong way |

### Resync

One button at the bottom of the phone's fan sheet. **It asks first:** "Resync the fan? The lid will move and
the fan may run and beep for up to a minute." Cancel does nothing. Resync holds Auto to reset the thermostat to 78°F and the air
to out, turns the fan off to close the lid, then puts back the mode, speed, lid, air, temperature and timer
Juno shows. Expect under a minute, with the lid moving and a run of beeps. The button reads "Resyncing…"
meanwhile, and any other tap cancels it in favour of what you tapped.

### To check on the fan

These are what the table above assumes. If one is wrong, the button order changes, not what you see:

- On with the lid already open (Vent to Manual) leaves it open.
- The speed the fan starts at. Juno measures it and steps from there.
- Holding Auto works from Off.
- What the fan does after losing power, in Auto and in Manual.
- The gap it needs between presses, which sets how long 1 to 10 takes.

---

## 4. Firmware

### Who does what

| Piece | Its job |
|---|---|
| **Fan board** | Presses one button when told. Measures volts, amps and the Auto light, and reports them. Nothing else |
| **Hub** | Everything it means: the mode, what to press next, whether it worked, the timer, speed from power, history, notifications |
| **Server** | Passes the fan's state out and requests in, as for the heater |
| **Phone, watch, hub screen** | Show what the hub says, and ask it for a state ("Manual, speed 6") |

### Hub to board: Bluetooth

Bluetooth works with Space Beam off; Wi-Fi in the van doesn't exist then. The hub's firmware already
reserves a connection for the fan beside the battery, heater, phone and watch.

- **Measurements are broadcast** about once a second, like the solar charger's. The hub hears them without
  connecting, so keypad changes show up at any time and the graph gets a point every minute.
- **Presses go over a connection.** The hub always holds it (since 2026-12-24; before, only while someone was watching), and reopens it on demand
  otherwise, which adds a second or two to the first tap, as with the heater.
- **One press at a time, each answered.** That's what lets the latest tap win. Each press is numbered, so
  if the connection drops in the middle, the hub asks which number was done last instead of pressing again.
- **The board only obeys the hub.** It wants a secret first, as the hub does from the phone.

### The fan board

- **Its own small firmware project** in this repo, on the same toolchain and Bluetooth library as the hub.
- **A press can never stick.** While one button is held, the fan ignores its keypad and remote. So the
  board times every release itself, and all buttons are released at start-up and after any fault.
- **Lights:** green means the hub is in contact; red flashes on each press.
- **Updates without taking it down.** Told by the hub, the board joins the van's Wi-Fi for ten minutes and
  takes a password-protected update from the Mac. The new version has 10
  minutes to prove it can be updated again: back on the Wi-Fi, and asked for an update over Bluetooth. If not,
  the old one returns (tested with a build whose Bluetooth was dead). The first install is over the USB adapter.
- **The two serial pins stay unused**, so there's room for an infrared LED later.

### The hub

- **One module decides the next press** from what's wanted, what's known and what's measured. It knows
  nothing about Bluetooth, so all of it can be tested on the Mac.
- **What it remembers** (mode, lid, air, set temperature, last speed, timer) is saved whenever it changes
  and survives a power cut. After one, the timer resumes from its last save, at most 15 minutes old.
- **Measured on the real fan (2026-12-23):** stopped 0.3 W; speeds 1 to 10 take 2, 3.6, 6.3, 11, 16, 19, 23, 31, 40 and 50 W. The lid's motor
  takes about 7 s and ends with a peak of 6 to 19 W. Reversing stops the fan for 5 s; slowing down, it coasts for about 4 s; both
  mislead a reading taken too soon. The board averages 128 readings: single ones missed by a watt.
- **Speed from power:** a calibration steps through all ten speeds once, about a minute, and the hub keeps
  the result. It allows for battery voltage, which changes the draw. It's started from the hub's console at
  install.
- **Console:** see the fan, send any request, press one button, calibrate, and simulate the fan on the bench.

### History, server and apps

- Two values join each minute of history: speed and mode. Older rows simply don't have them.
- The new history layout makes the hub start its week fresh once, then restore it from the server. So that
  update goes on with Space Beam up.
- The server's command route takes a fan request beside the heater's. The server is updated first, then the
  hub, then the apps; each step works with the older ones after it.
- The teal, the fan icon and the mockup links go into the design tokens, so all three screens share them.

### Tests, written first

**A simulated fan** that follows the manual: every button, the toggles, the lid's 7 seconds, the thermostat,
the 78°F reset, a power cut. The hub's module drives it on the Mac.

| Test | Proves |
|---|---|
| Every mode to every other, with the lid and air in each position | The fan ends up where it was asked |
| A new request at every step of every change | The latest one wins, and nothing is left halfway |
| Lost connection, board restart, hub restart and power cut at every step | Section 3's table, line by line |
| A press the fan ignores | One retry when it's measured, none when it isn't |
| Keypad use, seen and unseen | What's shown matches the fan, or Resync fixes it |
| Timer through a restart, and with the board unreachable | The fan always ends up off |
| Every button on the board | Released on time, even if the firmware hangs |
| Snapshot, history and command messages | The hub, server and app all read them the same |

The simulated fan is only as right as the manual. The checks in section 3 correct it once the cable is here.

### Order of work

Each step ends with its tests passing and a commit.

| # | Step | Needs |
|---|---|---|
| 1 | The hub's fan module and the simulated fan, on the Mac. **Done 2026-12-23**: `firmware/lib/core/src/fan.h`, `firmware/test/test_fan` | |
| 2 | The board's firmware (`fan-board/`). Flash it and check its broadcast, power sensor, button outputs and an update over Wi-Fi. **Done 2026-12-23:** flashed over serial; updates over Wi-Fi (`task fan:update`) and falling back from a bad one both work; the power sensor answers; every button is pressed for the right time at the right pin, ten in a row in 4.2 s (2.9 s with a 150 ms gap), and none sticks when the board is frozen on purpose. The Bluetooth link works, with this Mac in the hub's place: the board broadcasts its readings, takes presses only from someone with the shared secret, hangs up on anyone else within 5 s, and stays findable after connections cut off halfway. Ten presses take about 4.3 s. Wi-Fi is off unless an update is asked for over Bluetooth; until the hub can ask, `task fan:update` does it from the Mac, near the board | Board, USB adapter |
| 3 | Server, history and messages (`HUB.md` §8.5, §8.7, §8.10). **Built and tested 2026-12-23;** the server still has to be deployed. One set of example messages, `firmware/test/fixtures/fan.json`, is read by the hub's, server's and app's tests | You deploy the server |
| 4 | Hub: hears and controls the board, and runs the `fan` command. One install, then the Bluetooth checklist (`HUB-FIRST.md` §3.1). **Done 2026-12-23** with the board on the desk: the hub signs in 1.5 s after it's needed, and is back 2 s after the board restarts; press numbers and the lid carry on through restarts of either; a command sent as Juno sends it over Bluetooth is answered in 0.1 s; with no fan attached, Manual and Auto are tried twice, then dropped with "no change". The link stays up while someone's watching and is opened on demand otherwise. Console: `fan`, `fan release` (leaves the board to the Mac for ten minutes; `fan take` ends it), `fan calibrate`, `fan {"mode":"vent"}` | In the van, Space Beam up |
| 5 | Hub screen, then phone and watch, from the mockups. **Hub screen built and installed 2026-12-23**: the page and dashboard tile show while the `fan` setting is on; what they say and what works in each mode is `firmware/lib/core/src/fan_page.h`, tested. **Phone and watch built 2026-12-23**: what they say and ask is `JunoKit/Sources/JunoKit/FanControl.swift`, tested; they show the fan while the hub sends one. The watch's Timer button goes up a step per tap, and to Off after 4 h | You deploy the apps |
| 6 | On the real fan: section 3's checks, calibration, then every mode from every screen. **From the hub's console, 2026-12-23:** calibrated, and every mode right except the timer, which wasn't run. **Checked from the hub's screen, phone and watch, 2026-12-23.** Still to do: the timer | The fan wired up |

The `fan` setting that hid it until step 6 has been removed: its card is always there.

### Risks

| Risk | What covers it |
|---|---|
| The watts shown are off: VanTurtle doesn't publish its current sensor's resistor, so 10 mΩ is assumed | Speeds are found by comparison, so they're unaffected. Step 6 checks the watts against the battery's own amps |
| Low speeds draw too little to tell apart | Juno counts presses as well, and uses the measurement to tell running from stopped |
| A fifth device crowds the hub's Bluetooth | The slot is already reserved. The checklist runs right after step 4, and the fan can be switched off in the hub's settings |
| The board is out of reach of the hub, or a bad update leaves it silent | Signal strength is checked before it's mounted for good; the old version comes back by itself; the USB adapter is the last resort |
| Juno's idea of the lid or air is wrong | Starting or stopping the fan puts the lid right, entering Auto puts the air right, and Resync puts everything right. Going between Vent and Off doesn't: that only toggles the lid |

---

## 5. What it needs

| Part | Status |
|---|---|
| VanTurtle Smart Controller, unlocked | Have it |
| 3.3 V USB-to-serial adapter | Have it |
| Ethernet cable: short plug, all 8 conductors, about 1 m | **Needed**, not here yet. All control goes through it |

The fan's power wires run through the VanTurtle board: that powers it and measures the draw.

**Before the cable arrives** the board can be flashed and its power sensor, lights and Bluetooth checked.
Button presses, calibration and the tests above need the cable.

---

## 6. Decisions

| Decision | Status |
|---|---|
| Auto can be switched on and off, and its set temperature changed | Decided 2026-12-23 |
| Where the state can't be measured, Juno assumes it's the only controller | Decided 2026-12-23 |
| Version one uses the wall port only. Infrared may be added later, so the design leaves room for it | Decided 2026-12-23 |
| Four modes: Off, Vent, Auto and Manual; Auto and Manual start with air out | Decided 2026-12-23 |
| All controls sit beside the modes on one screen, not inside Manual | Decided 2026-12-23 |
| Air in is allowed in Auto too | Decided 2026-12-23 |
| Speed is a slider | Decided 2026-12-23 |
| In Auto the speed slider is read-only: gray, locked, showing the measured speed | Decided 2026-12-23 |
| The biggest thing on every fan screen: set temperature in Auto, speed in Manual. Air direction is a small reading | Decided 2026-12-23 |
| Lid buttons work only in Manual; dimmed in Off, Vent and Auto | Decided 2026-12-23 |
| On the hub dashboard the fan takes Air's tile, and Air moves into Inside | Decided 2026-12-23 |
| The fan's colour is teal | Decided 2026-12-23 |
| Resync asks for confirmation first | Decided 2026-12-23 |
| After losing power the fan stays off | Decided 2026-12-23 |
| Phone card order: Battery, Solar, Fan, Heater, then Fridge, Propane, Space Beam, Air | Decided 2026-12-23 |
| A timer, in Manual only | Decided 2026-12-23 |
| Timer in 5-minute steps; hold any − or + to go quickly | Decided 2026-12-24. On the hub; in the phone and watch apps |
| No timer setting with − and + on the watch: not needed | Decided 2026-12-24 |
| The hub holds the fan's state and runs the timer; the board only presses and measures | Decided 2026-12-23 |
| 24-hour graph in the first version, automations later | Decided 2026-12-23 |

---

## Sources

- [The wall port, traced](https://zef.studio/projects/maxxfan/): wired to the keypad, open/close on the
  7000K and 7500K, hot glue in the buzzer, motor wire voltages
- [VanTurtle custom firmware spec](https://vanturtle.com/vtsc-docs/custom-firmware-specification/) (pins,
  power sensor) and [port differences](https://vanturtle.com/vtafc-docs/differences-between-maxxfan-rj45-and-rj11-ports/)
- [MaxxFan Deluxe manual](https://wayfarervans.com/wp-content/uploads/2024/01/Manual_MaxxAir-Vent-Fan_7500K_2024.pdf)
  (keypad, remote, Auto, reset to 78°F)
- For infrared later: [7500K remote, decoded](https://github.com/skypeachblue/maxxfan-reversing) and
  [the full message layout](https://github.com/brown-studios/esphome-maxxfan-protocol)
- For infrared later: [LED at the fan](https://github.com/samba09/camper-maxxfan-ir), a working build with
  mounting notes
- [Lid motor current](https://github.com/brown-studios/minuet/blob/main/hardware/minuet/v4/design-and-errata.md):
  about 0.1–0.6 A while moving; the fan has no lid switch
- [Two 7000K/7500K fans on VanTurtle controllers](https://github.com/Born2Ski/MaxxFanBridge): On opens the
  lid, Off closes it, about 7 s
