# Roof fan: plan

Status: **features settled 2026-12-23; screens next.** Nothing is built, and nothing gets built until every
stage is approved.

| Stage | What it settles | Status |
|---|---|---|
| 1. Features | What the fan does in Juno | **Settled 2026-12-23** |
| 2. Screens | Hub, phone and watch mockups: "Roof fan" on [the design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk#artboard-MainFan) | **Draft, for review** |
| 3. Behaviour | What every tap, failure and offline case does | Not started |
| 4. Firmware | The fan board, then the hub, server and apps | Not started |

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
| **Air out / in** | Reverses the fan, with a pause of about 2 seconds | Auto and Manual |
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

## 3. What it needs

| Part | Status |
|---|---|
| VanTurtle Smart Controller, unlocked | Have it |
| 3.3 V USB-to-serial adapter | Have it |
| Ethernet cable: short plug, all 8 conductors, about 1 m | **Needed**, not here yet. All control goes through it |

The fan's power wires run through the VanTurtle board: that powers it and measures the draw.

**Before the cable arrives** the board can be flashed and its power sensor, lights and Bluetooth checked.
Button presses, calibration and the tests above need the cable.

---

## 4. Decisions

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
| Phone card order: Battery, Solar, Fan, Heater, then Fridge, Propane, Space Beam, Air | Decided 2026-12-23 |
| A timer, in Manual only | Decided 2026-12-23 |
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
