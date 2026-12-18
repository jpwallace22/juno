# Juno

A personal "van OS": an iPhone app, an Apple Watch app, an ESP32-S3 hub with a touchscreen, and a small
Cloudflare server. Together they read and control every device in the van, there and from anywhere.

The hub is the source of truth: the only thing that talks to the devices, and the one that decides what
every reading means. The wall screen, phone and watch all show its answers.

## How it fits together

```mermaid
flowchart LR
  subgraph VAN["In the van"]
    BAT[Redodo battery]
    HEAT[Velit gasoline heater]
    SOL[Victron solar charger]
    PRO[Mopeka propane sensor]
    FRI[Shelly fridge sensor]
    DISH[Starlink Mini]
    HUB["ESP32-S3 hub + 7-inch screen<br/>readings · history · notifications · logs"]
    PHONE[Juno on iPhone]
    WATCH[Juno on Apple Watch]
  end
  subgraph CLOUD["Cloudflare"]
    SRV["Worker + Durable Object<br/>(SQLite)"]
  end
  AWAY[Juno away from the van]

  BAT <-->|GATT| HUB
  HEAT <-->|GATT| HUB
  SOL -->|broadcast| HUB
  PRO -->|broadcast| HUB
  FRI -->|broadcast| HUB
  HUB -->|local HTTP| DISH
  HUB <-->|"Bluetooth: Juno service"| PHONE
  HUB <-->|"Bluetooth: Juno service"| WATCH

  HUB ==>|"TLS WebSocket, outbound,<br/>only while Starlink is on"| SRV
  SRV <-->|"WebSocket + HTTPS"| AWAY
```

- **In the van**, the phone and watch talk to the hub over Bluetooth.
- **Away**, Starlink on: the hub connects to the server, which relays it to Juno.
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
| Fan *(coming)* | VanTurtle, our own firmware | Planned |

Protocols: [`docs/RESEARCH.md`](docs/RESEARCH.md).

## Repo

| Path | What |
|---|---|
| [`firmware/`](firmware) | The hub (C++, PlatformIO, NimBLE, LVGL) |
| [`Juno/`](Juno) | iPhone app (SwiftUI) |
| [`Watch/`](Watch), [`WatchWidgets/`](WatchWidgets), [`Shared/`](Shared) | Watch app and complication |
| [`JunoKit/`](JunoKit) | The hub's messages and readings, shared by the apps (Swift package) |
| [`server/`](server) | Cloudflare Worker and Durable Object (TypeScript) |
| [`design/`](design) | Design tokens and the hub's fonts ([`docs/DESIGN.md`](docs/DESIGN.md)) |
| [`scripts/`](scripts) | Bluetooth probe, token generator, log reader (Go) |
| [`docs/`](docs) | Design, plans, research |

## Requirements

Xcode and XcodeGen, PlatformIO, Bun and Node 22+ (`nvm use default`), Go, Task, a Cloudflare account,
and the Apple Developer Program (for push notifications).

## Setup

| File (gitignored) | Copy from |
|---|---|
| `Juno/Secrets.swift` | `Juno/Secrets.swift.example` |
| `firmware/include/secrets.h` | `firmware/include/secrets.example.h` |
| `firmware/ota.ini` | `firmware/ota.example.ini` |
| `.env` | `.env.example` |
| `server/.dev.vars` | Two lines: the hub token and the app token |

## Tasks

`task` lists them all. The main ones:

| Task | Does |
|---|---|
| `test` | Every test |
| `app:sim`, `app:deploy` | Run Juno in the Simulator; install on the iPhone and watch |
| `hub:update`, `hub:console` | Update the hub over Wi-Fi; its console |
| `hub:flash`, `hub:monitor` | The same over USB |
| `server:deploy` | Deploy the server (`server:dev` to run it locally) |
| `status`, `live` | The van now; live |
| `logs` | Hub and server logs: `-- -since 2:49pm`, `-- -f`, `-- -health` |
| `tokens` | Regenerate the theme from `design/tokens.json` |

## Docs

| | |
|---|---|
| [`HUB.md`](docs/HUB.md) | The hub and server as built |
| [`HUB-FIRST.md`](docs/HUB-FIRST.md) | The hub as the source of truth |
| [`DESIGN.md`](docs/DESIGN.md) | The design system |
| [`NOTIFICATIONS.md`](docs/NOTIFICATIONS.md) | Push notifications |
| [`RESEARCH.md`](docs/RESEARCH.md) | Device protocols |

## Principles

- **The hub is the source.** Clients never keep or recompute its data.
- **Software never limits a device.** Commands pass straight through.
- **Offline is normal.**
- **Screens show data.** One design system everywhere.
