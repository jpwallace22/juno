# Juno

A personal "van OS": an iPhone app, an Apple Watch app and complication, an ESP32-S3 hub that lives in
the van, and a small Cloudflare server. Together they read and control every device in a camper van,
at the van and from anywhere.

Every device in the van (battery, solar, gasoline heater, propane tank, fridge sensor, Starlink) comes from
a different maker with its own app, and most of them only talk Bluetooth to one phone at a time. Juno
puts them on one screen. The hub watches them around the clock, keeps a week of history, raises alerts,
and, when Starlink is switched on, relays the van to Juno through the server, including heater control.

Built for one van and one person. It isn't an App Store app: it's installed from Xcode with a free
Apple account.

---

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
    HUB["ESP32-S3 hub<br/>history · alerts · relay"]
    PHONE[Juno on iPhone]
    WATCH[Juno on Apple Watch]
  end
  subgraph CLOUD["Cloudflare"]
    SRV["Worker + Durable Object"]
  end
  AWAY[Juno away from the van]

  BAT <-->|GATT| HUB
  HEAT <-->|GATT| HUB
  SOL -->|broadcast| HUB
  PRO -->|broadcast| HUB
  FRI -->|broadcast| HUB
  HUB -->|local HTTP| DISH

  BAT <-->|GATT| PHONE
  HEAT <-->|GATT| PHONE
  SOL -->|broadcast| PHONE
  PRO -->|broadcast| PHONE
  FRI -->|broadcast| PHONE
  PHONE -->|Wi-Fi| DISH
  BAT -->|GATT| WATCH

  HUB ==>|"TLS WebSocket, outbound,<br/>only while Starlink is on"| SRV
  SRV <-->|"WebSocket + HTTPS"| AWAY
```

- **At the van**, the phone reads each device directly over Bluetooth and the dish over Wi-Fi.
- **Away from it**, you switch Starlink on. The hub dials out to the server, uploads what happened while
  it was offline, and streams live readings while Juno is open. Heater commands go the other way.
- **Starlink is off most of the time**, so the hub is built to work offline: it records 7 days of
  per-minute history and queues alerts until it can deliver them.
- **Next:** the hub becomes the only thing that talks to the devices, with its own Bluetooth link to the
  phone and watch in the van. See [`docs/HUB-FIRST.md`](docs/HUB-FIRST.md).

## Devices

| Device | Model | How Juno reads it | Control |
|---|---|---|---|
| House battery | Redodo 12 V 280 Ah LiFePO4 | Connects and polls (one connection at a time) | — |
| Solar charger | Victron SmartSolar MPPT 100/30 | Encrypted broadcasts (Instant Readout), never connects | — |
| Gasoline heater | Velit | Connects and polls (one connection at a time) | On/off, mode, temperature, gear |
| Propane | Mopeka sensor under the tank | Broadcasts | — |
| Fridge | Shelly BLU H&T (BTHome) | Broadcasts | — |
| Internet | Starlink Mini | The dish's local gRPC-Web API | — |
| Fan *(coming)* | VanTurtle module, running our own firmware | Connects (two-way, like the heater) | Planned |

Protocol details and how each was verified: [`docs/RESEARCH.md`](docs/RESEARCH.md).

## What's in the repo

| Path | What | Built with |
|---|---|---|
| [`Juno/`](Juno) | iPhone app: device cards, detail views, heater control, remote mode, hub status and alerts | SwiftUI, CoreBluetooth |
| [`Watch/`](Watch), [`WatchWidgets/`](WatchWidgets) | Watch app and the battery complication | SwiftUI, WidgetKit |
| [`Shared/`](Shared) | Code shared by the watch app and complication | Swift |
| [`JunoKit/`](JunoKit) | Device decoders and the hub's message models, with tests | Swift package |
| [`firmware/`](firmware) | The hub: Bluetooth reads, heater commands, history, alert rules, server uplink, over-the-air updates with rollback | C++, ESP32-S3, PlatformIO, NimBLE |
| [`server/`](server) | Relay and memory between the hub and Juno | TypeScript, Cloudflare Workers, Durable Objects (SQLite) |
| [`scripts/`](scripts) | Read-only Bluetooth probe for checking device protocols from a Mac | Go |
| [`docs/`](docs) | Design, plans and research | — |
| `project.yml` | Xcode project spec (the `.xcodeproj` is generated) | XcodeGen |
| `Taskfile.yml` | Every build, test and deploy command | Task |
| `sim.sh`, `sim-watch.sh`, `deploy.sh` | Simulator runs and device install | Bash |

One set of captured device frames (`JunoKit/Tests/JunoKitTests/Fixtures/vectors.json`) is decoded by
both the Swift and the C++ test suites, so the app and the hub can't drift apart.

## Requirements

| Tool | For |
|---|---|
| Xcode (iOS 17 and watchOS 11 SDKs) and XcodeGen | The apps |
| An Apple account (free works; installs last 7 days) | Installing on a phone and watch |
| PlatformIO | The hub firmware and its tests |
| Bun, and Node 22 or newer | The server (Bun installs, Node runs Wrangler) |
| A Cloudflare account (free plan) | Hosting the server |
| Go | The Bluetooth probe |
| Task | Running everything below |
| websocat *(optional)* | Watching the live stream from the terminal |

## Setup

Secrets never go in the repo. Each one has a committed example next to it to copy and fill in.

| File (gitignored) | Copy from | Holds |
|---|---|---|
| `Juno/Secrets.swift` | `Juno/Secrets.swift.example` | Victron key, server address, app token |
| `firmware/include/secrets.h` | `firmware/include/secrets.example.h` | Device Bluetooth addresses, Starlink Wi-Fi, hub token, server host, OTA password |
| `server/.dev.vars` | — (two lines: hub token and app token) | Tokens for local runs; copied to Cloudflare by `server:secrets` |
| `.env` | `.env.example` | The server address, for the status tasks |
| `firmware/ota.ini` | — | OTA password for updates over Wi-Fi |
| `docs/DEVICES.local.md` | — | Personal device notes |

The hub and app tokens are 256-bit random values. The same app token goes in `server/.dev.vars` and
`Juno/Secrets.swift`; the same hub token in `server/.dev.vars` and `secrets.h`.

## Tasks

Run `task` with no arguments to list them all.

| Task | Does |
|---|---|
| `test` | Every test: JunoKit, the hub on the Mac, the server |
| **App** | |
| `app:sim` | Build Juno and run it in the iOS Simulator with demo data |
| `app:sim-watch` | Build the watch app and run it in the watch Simulator with demo data |
| `app:sim-remote` | Run Juno in the Simulator as if away from the van, against the real hub and server |
| `app:deploy` | Build once and install on the connected iPhone and watch, renewing signing that's about to expire (add `-v` after `--` for detail) |
| `kit:test` | JunoKit tests: decoders, shared vectors, hub messages |
| **Hub** | |
| `hub:build` | Build the firmware |
| `hub:test` | Native tests on the Mac: decoders, and weeks of simulated running with a leak-counting allocator |
| `hub:update` | Update the hub (the Waveshare) over the van Wi-Fi (the Mac on the Starlink Wi-Fi) |
| `hub:update-old` | Update the old dev-board hub the same way, if it's ever back in service |
| `hub:flash` | Flash over USB, when an update over Wi-Fi isn't possible |
| `hub:console` | The hub's console over Wi-Fi |
| `hub:monitor` | The hub's console over USB (press RESET first if it shows nothing) |
| `hub:bench` | Flash the new hub on the bench over USB: mock van data, no Wi-Fi (console with `hub:monitor`) |
| **Server** | |
| `server:install` | Install the server's packages |
| `server:test` | Server tests in the real Workers runtime |
| `server:check` | Type-check |
| `server:dev` | Run the server on this Mac (the hub can use it over the LAN) |
| `server:deploy` | Deploy to Cloudflare |
| `server:secrets` | Copy the tokens to Cloudflare without showing them |
| **Van** | |
| `status` | What the server holds for the van right now |
| `alerts` | The hub's alerts from the last 7 days |
| `live` | Watch the van live, as Juno does remotely |
| `probe` | The Bluetooth probe: `scan`, `victron`, `battery` or `heater` |

## Tests

| Suite | Where it runs | Covers |
|---|---|---|
| JunoKit | Mac (`swift test`) | Every decoder against the shared vectors; hub snapshot and message decoding against real hub output |
| Hub, decoders | Mac (PlatformIO native) | The C++ decoders against the same vectors |
| Hub, core | Mac, simulated 64-bit clock | 30–60 days of history, alerts, Wi-Fi on/off and the device table; memory use identical from day 2 to day 60 |
| Hub, screen | Mac | The screen's view model: what each tile says, tones, stale and never-heard readings |
| Server | Workers runtime (Vitest) | Auth, relay, live on/off, reconnects, backfill, event de-duplication, retention, settings |
| Probe | Mac (`go test`) | Protocol framing, no hardware |

## Docs

| Document | What |
|---|---|
| [`docs/HUB.md`](docs/HUB.md) | The hub and server design as built: architecture, firmware, server API, message reference, power and data budgets, failure modes, phases, build notes |
| [`docs/HUB-FIRST.md`](docs/HUB-FIRST.md) | Plan: the hub as the single source of truth, with a Bluetooth link to the phone and watch |
| [`docs/RESEARCH.md`](docs/RESEARCH.md) | The device protocols, and how each was confirmed on the real hardware |
| [`scripts/README.md`](scripts/README.md) | The Bluetooth probe |

## Principles

- **Software never limits a device.** Commands pass straight through, with no run limits, guards or rate
  limits. The heater has its own safeties.
- **Offline is normal.** Nothing depends on the internet being up; remote access is opt-in.
- **Free to run.** Cloudflare's free plan and a free Apple account. Push notifications wait for the paid
  Apple program.
- **Proven before a trip.** Long-running behaviour is tested in simulated time, not discovered on the road.
