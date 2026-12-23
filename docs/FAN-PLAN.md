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

Juno always shows the fan in one of five states, and you can go straight from any one to any other.

| State | Fan | Lid | You can set |
|---|---|---|---|
| **Off** | Stopped | Closed | |
| **Vent** | Stopped | Open | |
| **Air out / Air in** | Running | Open | Speed 1–10, direction |
| **Circulate** | Running | Closed | Speed 1–10. Air only blows down into the van, so there's no direction |
| **Auto** | The fan decides | The fan decides | Temperature 29–99°F, direction |

### Features

1. **On and off.** On returns to the last speed and direction. Off also closes the lid.
2. **Speed 1–10.** Pick any speed directly. The fan gets one message and beeps once, not once per step.
3. **Air out or air in.** The fan pauses about 2 seconds while it reverses.
4. **Open or close the lid** at any time, fan running or not. It takes about 7 seconds.
5. **Auto on or off, with a set temperature** you can see and change. The fan uses its own thermostat: it
   opens the lid and speeds up as the van warms, then stops and closes the lid once it's cool.
6. **Live power draw** in watts.
7. **Control from anywhere the heater can be controlled:** the hub, the phone and the watch in the van,
   and the phone from away while Space Beam is on.
8. **"Fan not heard"**, a silent notification like the other devices have.

### Where each feature appears

| | Hub | Phone | Watch |
|---|---|---|---|
| State, speed, lid, direction | Yes | Yes | Yes |
| On/off, speed, lid, direction | Yes | Yes | Yes |
| Auto and set temperature | Yes | Yes | Yes |
| Power draw | Yes | Yes | No |

### Not in the first version

- Automations, such as running the fan when CO₂ is high.
- Timers and schedules.
- Fan history graphs.

---

## 2. How Juno knows the state

The wall-panel port only has toggle buttons ("change the lid"), so it can never say which way the lid is.
The fan's **infrared remote** is different: every message carries the complete state (on/off, speed, lid,
direction, Auto, set temperature). So the fan board will act as the remote: it tells the fan exactly what
to be, rather than pressing toggles and keeping count.

| | How it's set | How it's confirmed |
|---|---|---|
| On/off | Exact | Measured: power draw |
| Speed | Exact | Measured: power draw, after a one-minute calibration |
| Lid | Exact | Probably: the lid motor's own draw while it moves (**to be tested**) |
| Direction | Exact | Probably: the 2-second pause in power draw (**to be tested**) |
| Auto | Exact | Measured: the fan's Auto light, over the Ethernet cable |
| Set temperature | Exact | Not measurable |

**What's certain:** infrared is one-way, so the fan never answers. Juno knows exactly what it asked for,
and power draw shows whether a fan that should be running is.

**If someone uses the keypad or the original remote:** on/off and speed changes show up through power draw.
A lid, direction or temperature change may not. The next command from Juno sets everything again, so it
can't stay wrong. Otherwise Juno assumes it's the only controller (decided 2026-12-23).

**If that isn't enough:** a small magnetic switch on the lid would measure open or closed directly. The
board should have a pin left for it. Not planned unless testing shows a need.

---

## 3. What it needs

| Part | Status |
|---|---|
| VanTurtle Smart Controller, unlocked | Have it |
| 3.3 V USB-to-serial adapter | Have it |
| **Infrared LED (940 nm) and a resistor**, wired to a spare pin on the board and aimed at the fan's receiver window | **To buy**, a few dollars |
| Ethernet cable: short plug, all 8 conductors, about 1 m | Not here yet. Now only needed to confirm Auto and as a backup way to press buttons |

The fan's power wires still run through the VanTurtle board: that powers it and measures the draw.

**Main risk:** the infrared message was decoded by other people from a 7500K remote, and several projects
use it on this model. We haven't tried it on this fan yet.

---

## 4. Decisions

| Decision | Status |
|---|---|
| Auto can be switched on and off, and its set temperature changed | Decided 2026-12-23 |
| Where the state can't be measured, Juno assumes it's the only controller | Decided 2026-12-23 |
| Add the infrared LED | **Open.** Without it: no set temperature on screen, and lid and direction are only counted |
| The five states in §1 | **Open** |
| What's left out of the first version | **Open** |

---

## Sources

- [VanTurtle custom firmware spec](https://vanturtle.com/vtsc-docs/custom-firmware-specification/) (pins,
  power sensor) and [port differences](https://vanturtle.com/vtafc-docs/differences-between-maxxfan-rj45-and-rj11-ports/)
- [MaxxFan Deluxe manual](https://wayfarervans.com/wp-content/uploads/2024/01/Manual_MaxxAir-Vent-Fan_7500K_2024.pdf)
  (keypad, remote, Auto)
- [7500K remote, decoded](https://github.com/skypeachblue/maxxfan-reversing) and
  [the full message layout](https://github.com/brown-studios/esphome-maxxfan-protocol)
- [Infrared LED at the fan](https://github.com/samba09/camper-maxxfan-ir), a working build with mounting notes
- [Lid motor current](https://github.com/brown-studios/minuet/blob/main/hardware/minuet/v4/design-and-errata.md):
  about 0.1–0.6 A while moving; the fan has no lid switch
- [Two 7000K/7500K fans on VanTurtle controllers](https://github.com/Born2Ski/MaxxFanBridge): On opens the
  lid, Off closes it, about 7 s
