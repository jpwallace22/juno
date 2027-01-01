# Juno

A personal "van OS": an iPhone app, an Apple Watch app, an ESP32-S3 hub with a touchscreen, and a small
Cloudflare server. Together they read and control every device in the van, there and from anywhere.

The hub is the source of truth: the only thing that talks to the devices, and the one that decides what
every reading means. The wall screen, phone and watch all show its answers. The one exception is the van's own locks and engine:
the server works those, through Ram's cloud.

## How it fits together

```mermaid
flowchart LR
  subgraph VAN["In the van"]
    BAT[Redodo battery]
    HEAT[Velit gasoline heater]
    FAN[MaxxAir roof fan]
    BOARD["Fan's board: ESP32<br/>presses its buttons, measures its power"]
    SOL[Victron solar charger]
    PRO[Mopeka propane sensor]
    FRI[Shelly fridge sensor]
    DISH[Starlink Mini]
    subgraph BOX["The hub"]
      AIR["SCD41 air sensor<br/>CO₂, temperature, humidity"]
      TILT[MPU-6050 tilt sensor]
      HUB["ESP32-S3 + 7-inch screen<br/>readings · decisions · history · logs"]
    end
    NEAR["Juno on iPhone<br/>and Apple Watch"]
  end
  SRV["Cloudflare server<br/>Worker + Durable Object"]
  APNS[Apple push]
  WX[Apple Weather]
  AWAY["Juno away<br/>from the van"]
  RAM["Ram's cloud"]
  LOCK["The van's locks<br/>and engine"]

  BAT <-->|Bluetooth| HUB
  HEAT <-->|Bluetooth| HUB
  FAN <-->|"cable to its<br/>wall-panel port"| BOARD
  BOARD <-->|Bluetooth| HUB
  SOL -->|broadcast| HUB
  PRO -->|broadcast| HUB
  FRI -->|broadcast| HUB
  AIR -->|I2C| HUB
  TILT -->|I2C| HUB
  DISH -->|Wi-Fi| HUB
  HUB <-->|Bluetooth| NEAR
  WX -->|"10 days of cloud,<br/>iPhone only"| NEAR
  HUB <==>|"only while Starlink is on"| SRV
  SRV <--> AWAY
  SRV --> APNS --> AWAY
  SRV <--> RAM <-->|the van's own modem| LOCK
```

- **In the van**, the phone and watch talk to the hub over Bluetooth.
- **Away**, Starlink on: the hub connects to the server, which relays it to Juno.
- **The weather** reaches the hub through the iPhone, which knows where the van is and usually has internet. With Juno open beside the van, it asks Apple when the hub's
  forecast is 3 hours old and hands over the next 10 days over Bluetooth, never the place itself. From it the hub works out when the battery will run out
  ([how](docs/HUB.md#when-the-battery-runs-out)); no screen shows that yet.
- **Offline** is normal: the hub keeps history, notifications and logs, and catches the server up later.

## Devices

| Device | Model | Control |
|---|---|---|
| Battery | Redodo 12 V 280 Ah LiFePO4 | — |
| Solar | Victron SmartSolar MPPT 100/30 | — |
| Heater | Velit (gasoline) | On/off, mode, temperature, gear |
| Propane | Mopeka sensor | — |
| Fridge | Shelly BLU H&T | — |
| Internet | Starlink Mini | — |
| Air, tilt | SCD41, MPU-6050 (on the hub) | — |
| Roof fan | MaxxAir MaxxFan Deluxe 7500K, through a VanTurtle board with our own firmware | Off, Vent, Auto, Manual: speed, lid, air, temperature, timer |
| Locks, engine | 2023 Ram ProMaster, through Ram's cloud | Lock, unlock, start, stop: from the iPhone and watch |

How each one talks: [`docs/DEVICES.md`](docs/DEVICES.md).

## Repo

| Path | What |
|---|---|
| [`firmware/`](firmware) | The hub (C++, PlatformIO, NimBLE, LVGL) |
| [`fan-board/`](fan-board) | The roof fan's board (C++) |
| [`Juno/`](Juno) | iPhone app (SwiftUI) |
| [`PhoneWidgets/`](PhoneWidgets) | The iPhone's widget (battery, inside, solar, and buttons for the fan off and Level) and leveling's Live Activity, in CarPlay and on the phone |
| [`Watch/`](Watch), [`WatchWidgets/`](WatchWidgets), [`Shared/`](Shared) | Watch app and complication |
| [`JunoKit/`](JunoKit) | The hub's messages and readings, shared by the apps (Swift package) |
| [`Juno/Skills.skillsbundle/`](Juno/Skills.skillsbundle/Skills/juno-van/SKILL.md), [`JunoSiriTests/`](JunoSiriTests) | What Siri is told about the van, and tests of what she can read and do ([how it works](docs/ARCHITECTURE.md#siri)) |
| [`server/`](server) | Cloudflare Worker and Durable Object (TypeScript) |
| [`design/`](design) | Design tokens, and the hub's fonts and pictures |
| [`scripts/`](scripts) | Mac tools (Go): Bluetooth probe, logs, crash reports, generators, the docs and rules checks |
| [`docs/`](docs) | How it all works (below) |
| [`CLAUDE.md`](CLAUDE.md), [`.claude/`](.claude) | Rules, skills and a safety hook for AI agents |

## Requirements

Xcode and XcodeGen, PlatformIO, Bun, Node 22 (`nvm install`), Go, Task, a Cloudflare account,
and the Apple Developer Program (for push notifications).

## Setup

`task setup`, once per clone: installs the linters and server tools, and turns on the checks at each commit. Then fill in:

| File (gitignored) | Copy from |
|---|---|
| `Juno/Secrets.swift` | `Juno/Secrets.swift.example` |
| `firmware/include/secrets.h` | `firmware/include/secrets.example.h` |
| `firmware/ota.ini` | `firmware/ota.example.ini` |
| `.env` | `.env.example` |
| `server/.dev.vars` | `server/.dev.vars.example` |

**The weather** comes from Apple's WeatherKit, which needs no key. At developer.apple.com, under Identifiers, tick WeatherKit for the iPhone app's ID in both
the Capabilities and the App Services tab. It can take half an hour to work. Without it the phone logs `weather: nothing from Apple`.

**A new worktree** made by Claude Code gets these from the main checkout (`.worktreeinclude`); after a plain `git worktree add`, copy them.
The builds fall back to the examples, but the hub, fan and app installs refuse them.

`task server:secrets` copies the tokens to Cloudflare. **A lost phone or watch:** put a new `VAN_TOKEN` in `server/.dev.vars` and
`Juno/Secrets.swift` and run it. The old one stops working the van's locks at once, on every device; then install Juno again on the others.

**A new `APP_TOKEN`** would lock out every app until it's installed again. So keep the one it has now in `server/.dev.vars` as `APP_TOKEN_OLD`,
put the new one there and in `Juno/Secrets.swift`, and run `task server:secrets`: the server takes both. Once every app has the new one, take the old
line out and run `wrangler secret delete APP_TOKEN_OLD` from `server/`.

The server's sign-in to Ram is three secrets, typed in with `wrangler secret put` from `server/`: `RAM_EMAIL`, `RAM_PASSWORD` and `RAM_PIN`.
They're nowhere else, `.dev.vars` included. Without them the van's commands fail and nothing else changes.

## Tasks

`task` lists them. The main ones:

| Task | Does |
|---|---|
| `check` | Everything: linters, tests, type checks, builds. Skips what hasn't changed; `task check --force` doesn't. CI runs the parts a push can affect (`.github/workflows`) |
| `fmt` | Fix the layout of every language |
| `test` | Every test, and the docs check |
| `deploy` | Install what changed since its last install, in order: server, hub, fan's board, iPhone and watch. On the van's Wi-Fi, near the fan. `--force` installs all |
| `app:sim`, `app:deploy` | Run Juno in the Simulator; install on the iPhone and watch |
| `hub:deploy`, `hub:console` | Install on the hub over Wi-Fi; its console |
| `hub:deploy:usb`, `hub:console:usb` | The same over USB |
| `hub:sign-in` | Give the hub a new Starlink sign-in, for Space Beam's data usage |
| `fan:deploy` | Install on the fan's board |
| `server:deploy` | Install on Cloudflare (`server:dev` to run it locally) |
| `status`, `live` | What the server holds for the van; the live stream |
| `logs` | Logs from the hub, server, phone, watch and fan board: `-- -since 2:49pm`, `-- -f`, `-- -health` |
| `trace` | One command, from the tap to the device and back: `-- 3fa9c1d2` |
| `crash` | The hub's last crash, as source lines |
| `bugs` | The open bugs, highest priority first, from the owner's own list (not in Git) |
| `design` | Rebuild the theme, the hub's fonts and its pictures from `design/` |

## Docs

| | |
|---|---|
| [`ARCHITECTURE.md`](docs/ARCHITECTURE.md) | The parts, who owns which data, how it moves, and where something new belongs. Start here |
| [`HUB.md`](docs/HUB.md) | The hub: what it reads and decides, its hardware, the fan, updates, logs, and what has bitten us |
| [`MESSAGES.md`](docs/MESSAGES.md) | What the hub, server and apps say to each other |
| [`NOTIFICATIONS.md`](docs/NOTIFICATIONS.md) | Every notification, and how it reaches a phone |
| [`DESIGN.md`](docs/DESIGN.md) | The design system |
| [`DEVICES.md`](docs/DEVICES.md) | Each device's protocol, byte by byte |
| [`scripts/README.md`](scripts/README.md) | The Mac's Bluetooth probe |
| [`firmware/patches/README.md`](firmware/patches/README.md), [`design/fonts/README.md`](design/fonts/README.md) | The patched libraries; the hub's fonts |

## Principles

- **The hub is the source.** Clients never keep or recompute its data.
- **Software never limits a device.** Commands pass straight through.
- **Offline is normal.**
- **Screens show data.** One design system everywhere.
