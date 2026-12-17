# Juno

A personal "van OS": an iPhone app, an Apple Watch app and complication, an ESP32-S3 hub with a 7"
touchscreen that lives in the van, and a small Cloudflare server. Together they read and control every
device in a camper van, at the van and from anywhere.

Every device in the van (battery, solar, gasoline heater, propane tank, fridge sensor, Starlink) comes from
a different maker with its own app, and most of them only talk Bluetooth to one phone at a time. Juno
puts them on one screen. **The hub is the source of truth**: it's the only thing that talks to the
devices, it decides what every reading means (levels, warnings, lows and highs), it keeps a week of
history, and it feeds the wall screen, the phone and the watch the same answers, in the van over
Bluetooth and away from it through the server.

Built for one van. It isn't an App Store app: it's installed from Xcode.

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
    HUB["ESP32-S3 hub + 7&quot; screen<br/>readings · history · alerts · logs"]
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

- **In the van**, the phone and watch connect to the hub over Bluetooth (a signed-in Juno service on the
  hub) and get the hub's readings, history and alerts; heater commands go back the same way. The hub's
  touchscreen shows the same thing on the wall.
- **Away from it**, you switch Starlink on. The hub dials out to the server, uploads what happened while
  it was offline (history, alerts, logs), and streams live readings while Juno is open. Heater commands
  go the other way. Juno switches between the two by itself.
- **Starlink is off most of the time**, so the hub works offline: it records per-minute history, queues
  alerts and logs, and catches the server up when it reconnects. After a restart it pulls its history
  back from the server (which keeps 30 days).
- **Until 2026-12-20** Juno can still read the devices itself (a switch in the Hub sheet), the way it
  worked before the hub. That code is removed then ([`docs/HUB-FIRST.md`](docs/HUB-FIRST.md) phase 6).
- **Next:** push notifications, once the paid Apple Developer Program is active
  ([`docs/NOTIFICATIONS.md`](docs/NOTIFICATIONS.md)).

## Devices

| Device | Model | How the hub reads it | Control |
|---|---|---|---|
| House battery | Redodo 12 V 280 Ah LiFePO4 | Connects: held while someone's watching, visited every 5 min otherwise | — |
| Solar charger | Victron SmartSolar MPPT 100/30 | Encrypted broadcasts (Instant Readout), never connects | — |
| Gasoline heater | Velit | Connects, like the battery | On/off, mode, temperature, gear |
| Propane | Mopeka sensor under the tank | Broadcasts | — |
| Fridge | Shelly BLU H&T (BTHome) | Broadcasts | — |
| Internet | Starlink Mini | The dish's local gRPC-Web API | — |
| Air | SCD41 CO2 sensor, on the hub | I2C | — |
| Tilt | MPU-6050, on the hub | I2C (for levelling, later) | — |
| Fan *(coming)* | VanTurtle module, running our own firmware | Connects (two-way, like the heater) | Planned |

The hub listens passively (it never asks the coin-cell sensors for scan responses, which drained them).
Protocol details and how each was verified: [`docs/RESEARCH.md`](docs/RESEARCH.md).

## What's in the repo

| Path | What | Built with |
|---|---|---|
| [`firmware/`](firmware) | The hub: Bluetooth reads and commands, the touchscreen, the Juno Bluetooth service, history, alert rules, logs, server uplink, over-the-air updates with rollback | C++, ESP32-S3, PlatformIO, NimBLE, LVGL 9 |
| [`Juno/`](Juno) | iPhone app: device cards with 24-hour sparklines, detail views, heater control, the hub link (Bluetooth or server) | SwiftUI, CoreBluetooth |
| [`Watch/`](Watch), [`WatchWidgets/`](WatchWidgets) | Watch app and its complication | SwiftUI, WidgetKit |
| [`Shared/`](Shared) | Code shared by the watch app and complication | Swift |
| [`JunoKit/`](JunoKit) | Device decoders and the hub's message models, with tests | Swift package |
| [`server/`](server) | Relay and memory between the hub and Juno: snapshot, 30 days of history, alerts, logs, health | TypeScript, Cloudflare Workers, Durable Objects (SQLite) |
| [`design/`](design) | The design system's tokens (colours, sizes, type, icons) and the hub's font sources | JSON |
| [`scripts/`](scripts) | The Bluetooth probe, the token generator (`tokens/`) and the log reader (`logs/`) | Go |
| [`docs/`](docs) | Design, plans and research | — |
| `project.yml` | Xcode project spec (the `.xcodeproj` is generated) | XcodeGen |
| `Taskfile.yml` | Every build, test and deploy command | Task |
| `sim.sh`, `sim-watch.sh`, `deploy.sh` | Simulator runs and device install | Bash |

One set of captured device frames (`JunoKit/Tests/JunoKitTests/Fixtures/vectors.json`) is decoded by
both the Swift and the C++ test suites, so the app and the hub can't drift apart.

## Design system

One set of tokens for the phone, the watch and the hub screen ([`docs/DESIGN.md`](docs/DESIGN.md)):
`design/tokens.json` holds the colours, sizes, type scale and icons, and `task tokens` writes them into
the app's `Theme.swift` and the hub's `theme.h` (`task tokens:fonts` also builds the hub's Nunito and
Lucide fonts). Every card follows one shape: icon and title in the device's colour, an accent edge, a
dot that's filled while live and outlined (with its age) once stale, the value, and a 24-hour sparkline
where the reading has one. New UI is mocked up and approved before it's built.

## Requirements

| Tool | For |
|---|---|
| Xcode (iOS 17 and watchOS 11 SDKs) and XcodeGen | The apps |
| An Apple account | Installing on a phone and watch (free: installs last 7 days; the paid program, needed for push notifications, is being set up) |
| PlatformIO | The hub firmware and its tests |
| Bun, and Node 22 or newer | The server (Bun installs, Node runs Wrangler: `nvm use default` first) |
| A Cloudflare account (free plan) | Hosting the server |
| Go | The probe, the token generator, the log reader |
| Task | Running everything below |
| websocat *(optional)* | Watching the live stream from the terminal |

## Setup

Secrets never go in the repo. Each one has a committed example next to it to copy and fill in.

| File (gitignored) | Copy from | Holds |
|---|---|---|
| `Juno/Secrets.swift` | `Juno/Secrets.swift.example` | Victron key, server address, app token |
| `firmware/include/secrets.h` | `firmware/include/secrets.example.h` | Device Bluetooth addresses, Starlink Wi-Fi, hub token, server host, OTA password |
| `server/.dev.vars` | — (two lines: hub token and app token) | Tokens for local runs; copied to Cloudflare by `server:secrets` |
| `.env` | `.env.example` | The server address, for the status and log tasks |
| `firmware/ota.ini` | `firmware/ota.example.ini` | OTA password for updates over Wi-Fi |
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
| `app:deploy` | Build once and install on the connected iPhone and watch (add `-v` after `--` for detail) |
| `kit:test` | JunoKit tests: decoders, shared vectors, hub messages |
| **Hub** | |
| `hub:build` | Build the firmware |
| `hub:test` | Native tests on the Mac: decoders, the screen's view model, weeks of simulated running |
| `hub:update` | Update the hub over the van Wi-Fi (the Mac on the Starlink Wi-Fi) |
| `hub:update-old` | Update the old dev-board hub the same way, if it's ever back in service |
| `hub:flash` | Flash over USB, when an update over Wi-Fi isn't possible |
| `hub:console` | The hub's console over Wi-Fi (`help` lists its commands) |
| `hub:monitor` | The hub's console over USB (press RESET first if it shows nothing) |
| `hub:bench` | Flash the hub on the bench over USB: mock van data, no Wi-Fi |
| **Server** | |
| `server:install` | Install the server's packages |
| `server:test` | Server tests in the real Workers runtime |
| `server:check` | Type-check |
| `server:dev` | Run the server on this Mac (the hub can use it over the LAN) |
| `server:deploy` | Deploy to Cloudflare |
| `server:secrets` | Copy the tokens to Cloudflare without showing them |
| **Van** | |
| `status` | What the server holds for the van right now |
| `logs` | The hub's and server's logs (14 days): `-- -since 2:49pm`, `-- -since 3h -f`, `-- -health -since 1d` |
| `alerts` | The hub's alerts from the last 7 days |
| `live` | Watch the van live, as Juno does remotely |
| `probe` | The Bluetooth probe: `scan`, `victron`, `battery`, `heater` or `hub` |
| **Design** | |
| `tokens` | Regenerate the app's and hub's theme from `design/tokens.json` |
| `tokens:fonts` | The same, plus the hub's fonts |

## Tests

| Suite | Where it runs | Covers |
|---|---|---|
| JunoKit | Mac (`swift test`) | Every decoder against the shared vectors; hub snapshot, day series and message decoding |
| Hub, decoders | Mac (PlatformIO native) | The C++ decoders against the same vectors |
| Hub, core | Mac, simulated 64-bit clock | 30–60 days of history, restoring it after a restart, alerts, Wi-Fi on/off, the device table; memory use identical from day 2 to day 60 |
| Hub, readings and screen | Mac | Levels and thresholds every screen shares; what each card says, stale and never-heard readings; the 24-hour series |
| Server | Workers runtime (Vitest) | Auth, relay, live on/off, reconnects, backfill and restore, event and log de-duplication, retention, settings, health samples |
| Scripts | Mac (`go test`) | Protocol framing; the log reader's time parsing |

## Docs

| Document | What |
|---|---|
| [`docs/HUB.md`](docs/HUB.md) | The hub and server as built: architecture, firmware, server API, message reference, budgets, failure modes, build notes |
| [`docs/HUB-FIRST.md`](docs/HUB-FIRST.md) | The plan that made the hub the single source of truth, its phases, and the audit of what clients may hold |
| [`docs/DESIGN.md`](docs/DESIGN.md) | The design system: tokens, the card, its states |
| [`docs/NOTIFICATIONS.md`](docs/NOTIFICATIONS.md) | Push notifications: every notification, its level, and how it behaves in the van, away and offline |
| [`docs/RESEARCH.md`](docs/RESEARCH.md) | The device protocols, and how each was confirmed on the real hardware |
| [`scripts/README.md`](scripts/README.md) | The Bluetooth probe |

## Principles

- **The hub is the source.** Readings, levels, thresholds and history are the hub's; the phone, watch and
  server never keep their own copies or work them out again.
- **Software never limits a device.** Commands pass straight through, with no run limits, guards or rate
  limits. The heater has its own safeties.
- **Offline is normal.** Nothing depends on the internet being up; remote access is opt-in.
- **Screens show data.** No advice or filler; one design system across the phone, watch and wall screen.
- **Free to run.** Cloudflare's free plan; the only cost is the Apple Developer Program, for push.
- **Proven before a trip.** Long-running behaviour is tested in simulated time, and every change is
  checked on the real hardware; logs and health history show what happened when nobody was watching.
