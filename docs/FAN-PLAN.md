# Roof fan: plan

Status: **draft, stage 1 (features)**, 2026-12-23. Nothing is built, and nothing gets built until every
stage is approved.

| Stage | What it settles | Status |
|---|---|---|
| 1. Features | What the fan does in Juno | **Draft, for review** |
| 2. Screens | Hub, phone and watch mockups, on the design canvas | Not started |
| 3. Behaviour | What every tap, failure and offline case does | Not started |
| 4. Firmware | The fan board, then the hub, server and apps | Not started |

**The fan:** MaxxAir MaxxFan Deluxe 7500K. Motorized lid, 10 speeds, air in or out, its own thermostat, a
keypad and an infrared remote.

---

## 1. What you can do

The fan has four main states, and you can go straight from any one to any other.

| State | Fan | Lid | Air | You can set |
|---|---|---|---|---|
| **Off** | Stopped | Closed | | |
| **Vent** | Stopped | Open | | |
| **Auto** | The fan decides | The fan decides | Out | Temperature 29–99°F |
| **Manual** | Running | Open | Out | Speed 1–10 |

Inside Manual there are two secondary options, both off whenever Manual starts:

- **Air in** instead of out.
- **Lid closed** with the fan running, to move air around inside. Air then only blows down into the van.

### Features

1. **Pick a state.** Manual starts at the last speed, air out, lid open. Off also closes the lid.
2. **Speed 1–10** in Manual. Pick any speed; the board steps the fan there. The fan beeps once per step.
3. **Air in** as an option in Manual. The fan pauses about 2 seconds while it reverses.
4. **Open or close the lid** with the fan stopped (Vent) or running (Manual). It takes about 7 seconds.
5. **Auto, with a set temperature** you can see and change. The fan beeps once per degree, and a
   change takes a few seconds (§2). The fan uses its own thermostat: it
   opens the lid and speeds up as the van warms, then stops and closes the lid once it's cool.
6. **Live power draw** in watts.
7. **Control from anywhere the heater can be controlled:** the hub, the phone and the watch in the van,
   and the phone from away while Space Beam is on.
8. **"Fan not heard"**, a silent notification like the other devices have.

### Where each feature appears

| | Hub | Phone | Watch |
|---|---|---|---|
| See the state, speed, lid, air direction and set temperature | Yes | Yes | Yes |
| Change the state, speed and set temperature | Yes | Yes | Yes |
| Air in and lid closed (Manual) | Yes | Yes | Yes |
| Power draw | Yes | Yes | No |

### Not in the first version

- Automations, such as running the fan when CO₂ is high.
- Timers and schedules.
- Fan history graphs.

---

## 2. How Juno controls the fan and knows its state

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
in the power draw. If they do, Juno would also notice lid and direction changes it didn't make. Also: that
open/close works through the port on this fan, and that air out stays selected after leaving Auto.

### Room for infrared later (possible, not planned)

The fan's remote sends the complete state in every message, so an infrared LED on the board would set the
lid, direction and temperature outright, with no counting or stepping. To keep that open:

- The hub and apps always ask for a **state** ("lid open, speed 6"), never a button press. Only the
  board's firmware would change.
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
| Four main states: Off, Vent, Auto (air out), Manual (air out) | Decided 2026-12-23 |
| Air in and lid closed stay as options inside Manual | **Open** |
| Graph, timer and automations: which are in the first version | **Open** |

---

## Sources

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
