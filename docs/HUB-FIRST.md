# Hub as the source of truth: plan

Draft 3 · 2026-12-12 · status: **phases 0–5 done** (2026-12-14; the hub runs the van; the phone, the watch and the hub screen read and control it through the hub; see `HUB.md` build notes)

Today Juno reads every device itself over Bluetooth and only uses the hub (through the server) when
it's away from the van. This plan makes the hub the only thing that talks to the devices. The phone,
the watch, the server and the hub's own screen all get the van from the hub.

When the hub is down, the makers' apps are the backup. Juno keeps no direct-Bluetooth fallback.

This plan replaces these parts of `HUB.md`: the per-card source choice (§3.2, §9.1), the planned LAN
link (§5.10), the `have`/`want` fill-in mode (§5.3) and phase 5b. Everything else there still holds.

> **Development rule, not a feature.** While the new Waveshare hub is being built, the old dev-board
> hub stays in service as the fallback, and you must be able to swap back to it at any time. So the hub
> ↔ server contract stays the same, or changes on both hubs together, and **you are told before any
> change that needs a hub flashed**, so you can get it onto the same Wi-Fi first. Juno does not support
> two hubs as a product feature. The rule ends when the old hub is retired. Details in §8.

---

## 1. The shape

```mermaid
flowchart LR
  subgraph Devices
    BAT[Battery<br/>GATT]
    HEAT[Heater<br/>GATT]
    BC[Solar · propane · fridge<br/>broadcasts]
    DISH[Starlink dish<br/>HTTP]
  end

  HUB["HUB<br/>only reader and commander<br/>state · history · rules · settings"]

  BAT --> HUB
  HEAT <--> HUB
  BC --> HUB
  DISH --> HUB

  HUB <-->|"BLE Juno service<br/>(in the van)"| PHONE[iPhone]
  HUB <-->|"BLE Juno service<br/>(in the van)"| WATCH[Watch + complication]
  HUB <-->|"TLS WebSocket<br/>(Starlink on)"| SERVER[Server]
  SERVER <-->|"WebSocket, HTTPS<br/>(away)"| PHONE
  SERVER <-->|"HTTPS polling<br/>(away)"| WATCH
  HUB -->|in-process| SCREEN[Hub screen]
```

- **One state, one protocol.** Everything the hub knows is already a `VanSnapshot` + `HubHealth` +
  events (`HUB.md` §8). The in-van link carries **the same messages** as the server link (§3.4), so the
  app has one message handler and two transports, not two code paths.
- **In the van the link is Bluetooth, not Wi-Fi.** Wi-Fi exists only while Starlink is on, and Starlink
  is off most of the time. The hub becomes a BLE peripheral (it serves the phone and watch) while
  remaining a central (it reads the devices). NimBLE does both at once on the S3.
- **Away from the van: unchanged.** Server → hub, as built in `HUB.md` Phases 4–5.

### Where each client gets the van

| Client | In the van | Away, Starlink on | Away, Starlink off |
|---|---|---|---|
| iPhone app | BLE to the hub | Server WebSocket `/app` | Server: last snapshot, "Van offline · last seen …" |
| Watch app | BLE to the hub | Server: polls `/snapshot`, commands via `POST /cmd` | Same, last snapshot |
| Complication | BLE `glance` read | Server `/snapshot` | Server `/snapshot` (old) |
| Hub screen | In-process | — | — |

## 2. What the hub does with the battery and heater

These two take one connection at a time, so who holds them decides whether the makers' apps work.

| Mode | When | Battery + heater |
|---|---|---|
| **Watching** | Juno is open on the phone or watch (BLE or remote), or someone is using the hub screen | Held, read every 5 s. Commands go straight out on the open connection |
| **Idle** | Nobody watching | Visit: connect, read, disconnect, every **5 min**. Feeds history, alerts (including heater faults), the remote snapshot and the watch complication |

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> Watching: BLE hello, server live on, or screen wakes
  Watching --> Grace: last watcher gone
  Grace --> Watching: a watcher returns
  Grace --> Idle: 30 s pass
  note right of Idle
    Visit every 5 min (~2 s each)
    Makers' apps free between visits
  end note
  note right of Watching
    Battery + heater held
    Read every 5 s, snap every 5 s
  end note
```

- When idle, a maker's app can connect any time except during a visit of about 2 s. If it holds the
  device, the hub's visit fails quietly and retries next time.
- "Watcher gone" means the BLE client disconnected or sent `live` off, the server sent `live` off, or the
  screen went dark. The 30 s grace matches remote live today.
- Broadcast devices (solar, propane, fridge) and the dish are unaffected: they're read continuously in
  both modes.

## 3. The in-van link: hub BLE service

### 3.1 GATT surface

One custom primary service, advertised by the hub under the name `Juno Hub` (the bench build:
`Juno Hub Bench`). The service UUID is in the advertisement and the name in the scan response.

| | UUID |
|---|---|
| Service | `7b2d0001-0e1d-4586-9787-30944a426a07` |
| `rx` | `7b2d0002-0e1d-4586-9787-30944a426a07` |
| `tx` | `7b2d0003-0e1d-4586-9787-30944a426a07` |
| `glance` | `7b2d0004-0e1d-4586-9787-30944a426a07` |

| Characteristic | Properties | Max value | Use |
|---|---|---|---|
| `rx` | Write, write without response | 512 B per write (one chunk) | App → hub messages (§3.4), chunked (§3.2) |
| `tx` | Notify | One chunk per notification (negotiated MTU − 3) | Hub → app messages (§3.4), chunked |
| `glance` | Read | ~32 B | Compact binary summary (§3.3). No session, no token |

- **Connections:** up to 2 app clients at once (phone + watch) on top of the hub's own device
  connections: battery and heater now, the fan (VanTurtle, custom firmware) later. The prebuilt SDK
  fixed NimBLE's limit at 3; the hub's builds rebuild the SDK with 5 (§6).
- **MTU:** the hub accepts up to 517. iOS typically negotiates 185 (older) to 517.
- **Auth:** the first message on `rx` must be `hello` with the app token (the same one the server
  checks). Until then the hub answers only `glance`, and drops `cmd`, `settings` and `hist`. Later, the
  hub screen can show a pairing code for proper Bluetooth bonding. (The heater itself has no
  authentication, so this already matches or beats the device it controls.)

### 3.2 Framing

A JSON message can be bigger than one BLE packet (a snapshot is ~700 B). Each message is split into
chunks; each chunk starts with a 3-byte header.

| Byte | Field | Meaning |
|---|---|---|
| 0 | Message number | 0–255, wraps. Same for every chunk of one message |
| 1 | Chunk index | 0-based |
| 2 | Chunk count | Total chunks in this message (1–255) |
| 3… | Payload | The next slice of the message's UTF-8 JSON |

- The receiver joins chunks by message number in index order and parses once all have arrived.
- A new message number while one is incomplete drops the incomplete one (no retries; BLE is reliable
  per link, so this only happens on reconnect).
- The framing lives in `lib/core` as plain C++, tested on the Mac like the rest; Swift gets the same
  rules, tested against shared fixtures.

### 3.3 `glance` layout

Little-endian. A field is "unknown" when its age is `0xFFFF`.

| Offset | Size | Field | Unit |
|---|---|---|---|
| 0 | 1 | Layout version | currently 1 |
| 1 | 4 | Snapshot time | Unix seconds |
| 5 | 1 | Battery SOC | % |
| 6 | 2 | Battery voltage | centivolts |
| 8 | 2 | Battery current (signed, + = charging) | deciamps |
| 10 | 2 | Battery age | seconds |
| 12 | 1 | Heater state | Velit machine state |
| 13 | 1 | Heater flags | bit 0 on, bit 1 thermostat, bit 2 °F |
| 14 | 1 | Heater set temperature | heater's unit |
| 15 | 1 | Room temperature (signed) | heater's unit |
| 16 | 2 | Heater age | seconds |
| 18 | 2 | Fridge temperature (signed) | deci-°F |
| 20 | 2 | Fridge age | seconds |
| 22 | 1 | Propane | % (from the full mark on the hub) |
| 23 | 2 | Propane age | seconds |
| 25 | 2 | Solar power | W |
| 27 | 2 | Solar age | seconds |
| 29 | 1 | Unread alerts | count, capped at 255. 0 until alerts have a read state |
| 30 | 1 | Hub flags | bit 0 server connected, bit 1 watching |

### 3.4 Messages over BLE

Same JSON as the server link (`HUB.md` §8) with three additions marked **new**.

**App → hub (`rx`)**

| `t` | Fields | Effect |
|---|---|---|
| `hello` **new for BLE** | `token`, `client` (`phone` or `watch`), `app` (version) | Authenticates and starts watching. Answered by `welcome` |
| `live` | `on` (bool) | `false` stays connected without holding devices; `true` resumes |
| `cmd` | `id`, `heater` (§3.5) | Heater command. Answered by `ack` |
| `settings` | `v` (the version the app last saw) + any settings fields (§3.6) | Changes settings. Answered by `settings` |
| `hist` **new** | `from`, `to` (Unix minutes) | Asks for history rows. Answered by `hist` chunks |

**Hub → app (`tx`)**

| `t` | Fields | When |
|---|---|---|
| `welcome` | `fw`, `boot`, `cfg` (settings version), plus a first `snap` right after | After a valid `hello` |
| `snap` | `at`, `s` (snapshot), `h` (health) | Every 5 s while watching |
| `event` | `boot`, `id`, `at`, `lvl`, `rule`, `text` | When a rule fires |
| `ack` | `id`, `ok`, `why` (on failure), `heater` (state read back) | After each `cmd` |
| `settings` | `v` + all settings fields | After `welcome` if newer than the app's, and after any change |
| `hist` | `rows` (same row format as the server, `HUB.md` §8.7), `more` (bool) | In reply to `hist`, in batches of up to 60 rows |

### 3.5 Heater command

The `heater` object of a `cmd`. Fields are applied in this order; any combination is allowed. Nothing is
limited or checked beyond what the heater itself accepts.

| Field | Type | Meaning |
|---|---|---|
| `on` | bool | Start (in the mode given by `thermostat`, default thermostat) or stop |
| `thermostat` | bool | Without `on`: switch mode thermostat ↔ manual |
| `temp` | integer | Set temperature, in the heater's own unit |
| `gear` | integer | Fan gear 1–5 (manual mode) |

**Ack reasons** (`why` when `ok` is false):

| `why` | Meaning |
|---|---|
| `heater-not-responding` | The heater didn't answer over BLE (in use by its app, out of range) |
| `bad command` | The `heater` object couldn't be read |
| `nothing to do` | No known field in `heater` |
| `not-authorized` **new** | BLE client sent `cmd` before a valid `hello` |
| `van-offline` | Server only: the hub isn't connected (unchanged) |
| `no-answer` **new** | `POST /cmd` only: the hub took the command but didn't answer within 20 s |

### 3.6 Settings (owned by the hub)

Kept in the hub's flash (NVS), versioned with `v`. Each change bumps `v`.

| Field | Type | Meaning |
|---|---|---|
| `propaneSensor` | string | Which Mopeka sensor is the tank |
| `propaneFullMM` | integer | Level of a full tank (mm); propane % is computed on the hub |
| `tz` | string | POSIX timezone, for the hub's clock and day boundaries |
| `rules` | list | Each rule's `on` and threshold (`HUB.md` §5.6, §8.8). Stored; applied in a later step |

```mermaid
sequenceDiagram
  participant App as Juno (phone)
  participant Hub
  participant Srv as Server
  alt in the van
    App->>Hub: settings (BLE)
  else away, Starlink on
    App->>Srv: PUT /settings
    Srv->>Hub: settings
  end
  Hub->>Hub: apply, save to flash, v+1
  Hub-->>App: settings (BLE clients)
  Hub-->>Srv: settings (when connected)
  Srv-->>App: settings (remote clients), kept as the copy for /settings reads
```

- Edits made away while the hub is offline wait on the server and reach the hub on its next connect,
  as today. The hub's version is the authority; the server stores what the hub sends back.

### 3.7 A session in the van

```mermaid
sequenceDiagram
  participant App as Juno (phone or watch)
  participant Hub
  participant Dev as Battery + heater
  App->>Hub: connect, subscribe to tx
  App->>Hub: hello (token, client)
  Hub-->>App: welcome, snap
  Hub->>Dev: connect and hold (watching)
  loop every 5 s
    Hub->>Dev: read
    Hub-->>App: snap
  end
  App->>Hub: cmd (heater on)
  Hub->>Dev: heater frame on the held connection
  Hub->>Dev: read status until it changes (≤ 8 s)
  Hub-->>App: ack (state read back)
  App--xHub: app closed / out of range
  Note over Hub: 30 s later: drop devices, back to idle (5-min visits)
```

## 4. What changes, piece by piece

### Hub firmware
1. BLE peripheral: advertise the Juno service, accept up to 2 app clients, `rx`/`tx`/`glance` (§3).
2. Message router shared by the server uplink and the BLE link: the same `cmd`, `live`, `settings`
   and `hist` handling, replying to whichever link asked.

```mermaid
flowchart LR
  BLE[BLE link<br/>rx / tx] --> R[Message router]
  WS[Server uplink<br/>WebSocket] --> R
  R --> M[Mode<br/>watching / idle]
  R --> C[Heater commands]
  R --> S[Settings in flash]
  R --> H[History reads]
  ST[State store] --> R
  R -->|snap, event, ack, settings, hist| BLE
  R -->|snap, beat, event, ack, settings, hist| WS
```

3. Watching / idle modes (§2), replacing today's 60 s visits and 10 s remote-live visits.
4. Settings move to the hub (§3.6). Juno edits them with `settings`; the server keeps a copy.
5. Console: `clients` (who's connected over BLE, with RSSI and how long).

### Server

| Change | Detail |
|---|---|
| **New `POST /cmd`** | For the watch away from the van: watchOS doesn't allow it WebSockets (Apple TN3135). App token. Body: `id`, `heater` (§3.5). Waits up to 20 s for the hub's ack and returns it as JSON (`id`, `ok`, `why`, `heater`). If the hub isn't connected: `ok` false, `why` `van-offline`, `lastSeen` |
| **Settings from the hub** | The hub sends `settings` on connect and after each change; the server stores it and relays it to apps. `PUT /settings` still forwards edits to the hub |
| **New `GET /settings`** | App token. Returns the server's copy (the hub's last report) |
| Unchanged | `/hub`, `/app`, `/snapshot`, `/history`, `/events`, remote `cmd` and `live` |

### iPhone app
1. **`HubLink`** (shared with the watch): one message handler (today's `RemoteVan.handle`), two
   transports: `HubBLE` (in range) and the server (out of range).

```mermaid
stateDiagram-v2
  [*] --> Searching
  Searching --> BLE: hub found and welcome received
  Searching --> Server: no hub within 5 s
  Server --> BLE: hub found (background scan)
  BLE --> Server: hub link lost for 10 s
  note right of BLE: "via hub"
  note right of Server: "remote" (or "van offline · last seen …")
```

2. **Cards read only `VanSnapshot`.** The heater sheet sends `cmd` and shows pending until the `ack`
   (the remote path already does this). Starlink comes from the hub too.
3. **Removed:** direct device code in `VanBLE` (battery, heater, Victron, Mopeka, BTHome scanning and
   decoding), the direct Starlink reader (`SpaceBeam`), `LocalPresence` (no more false "silent"
   alerts: the phone never holds a device), phone-side fridge history, and the Victron key in
   `Secrets.swift`.
4. **New:** a "via hub / remote" indicator replaces the per-card source logic. History screens ask the
   hub (`hist`) in the van and the server (`/history`) away.

### Watch
- **In the van:** `HubLink` over BLE to the hub, so it works with the phone away and no internet.
  Opening the app connects at once and streams every 5 s.
- **Away, Starlink on:** the server, over the watch's own internet (through the iPhone, Wi-Fi or
  cellular). Polls `/snapshot` every 5 s while open; heater commands with `POST /cmd`.
- **Complication:** watchOS background refresh (~every 15 min, within WidgetKit's budget).

```mermaid
flowchart TD
  T[Background refresh] --> Q{Hub in BLE range?}
  Q -->|yes| G[Read glance]
  Q -->|no| S[GET /snapshot]
  G --> U[Update complication]
  S --> U
  A[Background scan sees the hub's service] --> G
```

- `WatchLink` (phone → watch propane settings) goes away; the hub owns them.

### JunoKit
- Keeps the models (`VanSnapshot`, `HubHealth`, `ServerMessage`, display types) and gains the framing
  and `glance` parsing.
- The Swift device decoders (Redodo, Victron, Velit, Mopeka, BTHome, Starlink) and their tests are
  deleted once the app no longer uses them. The C++ decoders become the only ones, still tested against
  `vectors.json`. The Go probe stays for protocol work on the Mac.

## 5. Phases

Each phase ends with a check you can see, and nothing is deleted until its replacement has run in
the van. Development happens on the new hub (the Waveshare 7″): on the bench with mock data and no
Wi-Fi for phases 0–1, in the van from phase 2 (§8.4). The old hub stays usable as the fallback until phase 6
(§8).

The screen comes in at phase 0, not at the end. It's the biggest load on the hub: it streams from
PSRAM constantly, competing with Wi-Fi, TLS and both Bluetooth roles for memory and bandwidth. With
it running from the start, every later phase is measured on the real load. Screen features that need
later phases (watching, controls, settings) arrive with those phases.

```mermaid
flowchart LR
  P0[0 Port to Waveshare<br/>+ read-only screen] --> P1[1 BLE service<br/>+ framing]
  P1 --> P2[2 Modes + settings<br/>screen counts as watching]
  P2 --> P3[3 HubLink<br/>behind a flag]
  P3 --> P4[4 Heater + settings<br/>via HubLink and the screen]
  P4 --> P5[5 Watch<br/>+ complication]
  P5 --> P6[6 Cut over, delete<br/>retire the old hub]
  P6 -.-> P7[7 In-van alerts<br/>optional]
  D[Screen design:<br/>cards, sizes, night dimming] -.-> P0
  D -.-> P4
```

| # | What | Done when |
|---|---|---|
| 0 | **Port the hub firmware to the Waveshare** (its pins, PSRAM, USB port) with no feature changes, **plus a read-only screen** drawn from the hub's state. SCD41 and MPU-6050 readings join the snapshot as new optional fields (additive, §8.2) | On the bench, with mock data, the new hub runs state, history, alerts and the screen, which shows live readings with no drift while Bluetooth scans, and free internal memory is measured. The van builds (old and new hub) compile. The uplink, OTA and memory with Wi-Fi and TLS are proven in phase 2, in the van |
| 1 | **Hub BLE service + framing** (firmware; native tests for framing and the router) | A Mac test client (Go probe) connects, sends `hello`, receives `snap` every 5 s. Memory measured with the screen on |
| 2 | **Modes** (watching / idle) and settings on the hub. **Using the screen counts as watching** | The new hub replaces the old one in the van and reads the real devices. Console shows the battery/heater held while a client watches or the screen is in use, and visited every 5 min otherwise; with Juno closed, the makers' apps connect between visits |
| 3 | **`HubLink` in the app** with both transports, behind a debug flag, next to the old code | In the van, every card fills from the hub over BLE; walking out of range switches to the server (with Starlink on) |
| 4 | **Heater control and settings through `HubLink`, and the same controls on the screen** (one command path) | Heater on/off/mode/temp from the phone via the hub over BLE and from the screen, with the ack read back |
| 5 | **Watch on `HubLink`** (BLE in the van, `/snapshot` + `POST /cmd` away) + complication (also closes audit §9 #1 and #3) | In the van with the phone in airplane mode, and away with Starlink on, the watch app and complication update and the heater responds |
| 6 | **Cut over and delete** the direct paths (app, watch, JunoKit decoders), update `HUB.md`, **retire the old hub** (ends §8) | A week in the van on the new hub only; the app no longer requests Bluetooth access to any device but the hub |
| 7 | *(optional)* **Alerts in the van without the paid program:** iOS wakes Juno in the background for the hub's BLE `event` notifications and shows a local notification | A "fridge warm" event reaches the phone's lock screen in the van |
| — | **Screen design**, alongside phases 0–4: which cards, sizes, touch targets, dimming at night | A layout agreed before phase 0's screen is built, extended for phase 4's controls |

## 6. Risks

| Risk | Plan |
|---|---|
| **The hub is now the single point of failure** | You've accepted this (the makers' apps are the backup). OTA rollback and the watchdog already exist; the app shows "Hub not reachable · last seen …" clearly instead of blank cards |
| **Radio and memory load:** Wi-Fi + TLS + BLE central (scan + 2 links) + BLE peripheral (2 clients) | Measure free internal heap and scan gaps in phase 1 (`heapLowKB` is already reported). The S3 had 158 KB free with Wi-Fi, 107 KB with TLS |
| **Bluetooth connection limit: 3**, fixed in the prebuilt SDK (`CONFIG_BT_NIMBLE_MAX_CONNECTIONS`). Watching needs 4 (battery, heater, phone, watch), 5 once the fan arrives | **Done 2026-12-13:** every hub build rebuilds the SDK with 5 connections and 7 controller activities (scan, advertise, 5 links; pioarduino `custom_sdkconfig`); the hub reports it at boot. Proven with real devices in the van |
| **Losing per-device control:** today, if the hub is wedged, the app still works | Accepted. Juno shows the hub's state; the makers' apps take over |
| **A server change strands the old hub** while it's still the fallback | §8: additive changes, and any breaking change announced and flashed to both hubs before the server deploys |
| **Heater command latency** through an extra hop | Held connection while watching, so a command is one BLE write on each side; measure in phase 4 |

## 7. Decisions

- **2026-12-09: idle visits every 5 min** (was 60 s). 5× fewer heater connections; battery/heater
  history at 5-min steps (broadcast devices stay per-minute); changes noticed up to 5 min late while
  nobody watches.
- **2026-12-09: no per-device on/off for the hub's connections.** Per-card configuration comes later
  with configurable notifications.
- **2026-12-12: the new hub starts on the bench** for phases 0–1, then replaces the old hub in the van
  from phase 2 (§8.4). **2026-12-13:** the bench is mock data only, with no Wi-Fi and no server.
- **2026-12-12: the screen comes in at phase 0, not at the end.** It's the biggest load on the hub, so
  every phase is measured with it running. Its controls and settings arrive with phases 2 and 4.
- **2026-12-12: the old hub stays usable during development (not a feature).** Until the old hub is
  retired, the hub ↔ server contract stays the same or changes on both hubs together, and any change
  that needs a hub flashed is announced first (§8).
- **2026-12-13: no Bluetooth range measurement.** The van is small; everything is in range.
- **2026-12-13: settings move to the hub in phase 2**, not phase 4. The propane full mark and sensor
  were kept on the phone only because Juno predates the hub. **2026-12-13:** no "Set as full" button
  anywhere: the full mark is measured once, after the next refill, and set in the hub's settings.
  The hub is the source: its snapshot's propane card carries `pct` and `lb` worked out from that mark,
  and Juno shows them (its own estimate only for a hub that doesn't send them). The server keeping the hub's copy waits
  until something reads it remotely.
- **2026-12-13: the screen sleeps after 2 min without a touch** (a default, to become a setting). It
  must sleep: while awake it counts as watching and holds the battery and heater.
- Everything else above (UUIDs, framing, `glance` layout, the `POST /cmd` timeout, `HubLink`'s switch
  timings) is a default unless you say otherwise.

## 8. Development rule: keep the old hub usable

**Ended 2026-12-17: the old hub is retired.** Only the Waveshare hub is supported; this section is kept
as a record.

**This is not a feature.** Juno is built for one hub. This section is a rule for the development
period only. While the new hub (Waveshare 7″) is built and proven, the old hub (the ESP32-S3 dev board
in the van today) is the fallback, and you can swap back to it at any time. The rule **ends when the
old hub is retired**, once the new hub has run the van on its own. After that, nothing here applies,
and nothing in Juno, the server or the firmware should be designed around two hubs.

### 8.1 What "usable" means

The old hub keeps doing exactly what it does today with the live server: reads, history, alerts,
remote live data and heater commands. It does **not** need to get new features (the BLE service,
modes, the screen). While it's the hub in the van, Juno simply has what the old hub offers today, and
the in-van BLE link isn't there.

### 8.2 The contract that must not break

"The contract" is everything one side relies on from the other over the server link (`HUB.md` §7–§8):

| Part | What it covers |
|---|---|
| Connection | The `/hub` WebSocket path, TLS, the hub token in the `Authorization` header |
| Hub → server messages | `hello`, `beat`, `snap`, `hist`, `event`, `ack`, and each one's fields and meaning |
| Server → hub messages | `welcome`, `live`, `cmd`, `settings`, and each one's fields and meaning |
| Formats | The snapshot field names, the 13-column history row, event ids per boot, the heater command fields, settings fields and versions |
| Behaviour | Backfill after `welcome`, streaming while `live` is on, one `ack` per `cmd`, the server sending its settings to a hub whose `cfg` is older |

Both sides already **ignore message types they don't know**, and the hub ignores fields it doesn't
know. That decides what's safe:

| Kind of change | Example | Old hub keeps working? | Flash needed? |
|---|---|---|---|
| New app-side endpoint | `POST /cmd`, `GET /settings` | Yes | No |
| New message the new hub *may* send | `settings` from the hub on connect | Yes, if the server doesn't require it | No |
| New optional field | CO₂ in the snapshot | Yes: the server and Juno treat it as missing | No |
| New server → hub message | Anything new | Yes, it's ignored | No |
| Renamed or removed field or message, changed meaning, units or row format | Reordering the history row | **No** | **Both, before the server deploy** |
| Path, auth or TLS change | A new token scheme | **No** | **Both, before the server deploy** |

### 8.3 How a contract change goes

```mermaid
flowchart TD
  A[A change touches the hub ↔ server contract] --> Q{Does the old hub's<br/>current build keep working?}
  Q -->|"yes: additive (§8.2)"| D1[Deploy]
  Q -->|no| T[Tell you first:<br/>what changes, which hubs, why]
  T --> W[You bring each hub onto<br/>the same Wi-Fi as the Mac]
  W --> F[Flash both hubs]
  F --> S[Deploy the server]
  S --> V[Check each hub connects<br/>and streams]
```

- **Additive first.** Changes are designed to be additive whenever possible, so the old hub never
  needs flashing.
- **Breaking changes are announced before any code is written**, with the list of hubs to flash. The
  server deploy waits until both are flashed.
- Every phase summary says whether it touched the contract.
- Which build a hub runs is already visible: `fw` in `hello`, shown in Juno's Hub sheet and `task status`.

### 8.4 Where the new hub runs

The new hub **starts on the bench**, and moves into the van as the hub from phase 2. On the bench no
van devices are in range.

| | Phases 0–1 (bench) | Phase 2 on (van) |
|---|---|---|
| Wi-Fi and server | None: the bench never joins Wi-Fi, so the live server and the old hub are untouched. The clock waits for internet time, so it shows a placeholder | The van Wi-Fi and the live server |
| Old hub | Stays in the van as the hub, on the live server | Powered off, kept as the fallback |
| Van devices | **Mock data** (below) | The real devices |
| CO₂ and tilt | The real sensors on the board | The real sensors |
| Flashing | USB | Over the van Wi-Fi |

**Mock data** exists to get readings onto the screen for UI work. It isn't a simulator. A bench build setting (off in the van build) fills the hub's state with plausible
values for every device that drift a little over time, and a heater command simply changes the mock
heater's state. Everything after that (state, history, alerts, screen) is the real code. It's
dev-only, like the rest of §8.

### 8.5 One hub at a time

Only one hub runs at once. The server keeps only the newest hub connection, and two hubs would take
turns holding the battery and heater. Swapping means powering one off, then the other on.

## 9. Audit: what the clients still own that the hub should (2026-12-13)

**Rule from here on: the hub is the source.** A client (the phone, the watch, the hub's own screen)
shows what the hub says. It doesn't keep its own copy of hub data, work out its own version of a hub
value, or apply its own thresholds. The audit below lists every place that breaks this rule, found after
propane's fill turned out to be worked out on the phone. Each item is closed in the order of §9.2 and
marked here when done.

### 9.1 Findings

| # | What | Why it's wrong | Fix | Phase | Status |
|---|---|---|---|---|---|
| 1 | **The watch complication connects to the battery itself** every ~15 min in the background (`Watch/BatteryBackground.swift`) | The battery takes one connection at a time: the watch competes with the hub for it and can bump the hub's held link or fail its visits | The complication reads the hub's `glance` (§3.3), in the van over BLE and away from `/snapshot` | 5 | **Built** 2026-12-13 (`GlanceBackground`; `BatteryBackground` deleted); **done**, working on the watch 2026-12-14 |
| 2 | **Heater limits in the clients:** set temperature clamped to 40–99 °F / 4–37 °C and gear to 1–5 (JunoKit `Velit.frame`, `RemoteHeaterCommand`, `VanBLE`, `HeaterControlView`, the watch) | Breaks the standing rule (no device limits); the hub's screen sends values unclamped, so the two already differ | Remove the clamps; commands pass through as chosen | now | **Done** 2026-12-13 (the watch's crown turns 0–255 for temperature, the command's byte; gears stay 1–5, the heater's five) |
| 3 | **Which propane sensor is the tank:** the phone stores its own (UserDefaults) and hands it to the watch (`WatchLink` / `PhoneLink`); the watch prompts "hold SYNC" until it arrives | The hub already knows (its address, or the `propaneSensor` setting) | Delete the claim and the hand-off; the watch reads the hub | 5–6 | **Built** 2026-12-13: the watch takes the hub's sensor ID with its first snapshot; `WatchLink` / `PhoneLink` deleted. The phone's own claim goes with the old path (#10) |
| 4 | **Fridge 24 h low/high** kept on the phone (`FridgeHistory`), from only what the phone heard | The hub keeps 7 days of per-minute history | Read it from the hub | after 5 | **Done** 2026-12-14: the hub works out the 24 h low and high from its history (`lib/core` sample.h, native test) and sends them on the fridge card (`lo` / `hi`: °F and seconds ago); Juno shows them. Its history is in memory, so the range restarts with the hub. The phone's own record stays only for a hub that sends none (goes with #10) |
| 5 | **Alert read state** only on the phone (`alerts.readUpTo`); the watch and the hub's screen can't know it, and `glance`'s unread count is a fixed 0 | The hub owns the alerts | The hub keeps read state; clients send "read" | after 5 | **Done** 2026-12-14: hub settings `alertsReadAt` / `alertsClearedAt`. Juno's "mark read" and "clear" write them (Bluetooth in the van, `PUT /settings` away) and every device takes them from the hub; the phone seeds the hub once with what it had. `glance`'s unread count is real (alerts newer than "read") |
| 6 | **The propane tank model** (empty, full, capacity) still in the app as a fallback | The hub sends `pct` and `lb` from its own model (done 2026-12-13) | Delete with the old path | 6 | Open (fallback only) |
| 7 | **Fridge "too warm":** the phone says above 40 °F; the hub's screen turns amber above 41 °F; the alert rule has its own threshold | One reading, three answers | The hub decides the state and sends it (`fridge.state`: cold / warm above 40 °F / freezing below 33 °F; the alert uses the same line) | after 5 | **Done** 2026-12-14: firmware `lib/core/readings` (native tests) decides it; the hub's screen, alerts and snapshot use it; Juno shows the snapshot's answer (its own logic only for a hub that sends none) |
| 8 | **Battery colours and time left:** the phone has its own trend calculation and cut-offs; the hub's screen uses 50/20 % and remaining ÷ current; the low-battery alert fires at 25 % | Different numbers on different screens | The hub works out time left and the level's state and sends them (`battery.level`: green from 50 %, amber below 50, red below 20; `battery.eta`: Juno's formula; the low alert stays below 25 % for 5 min) | after 5 | **Done** 2026-12-14: firmware `lib/core/readings` (native tests) decides it; the hub's screen, alerts and snapshot use it; Juno shows the snapshot's answer (its own logic only for a hub that sends none) |
| 9 | **When a reading counts as old:** the phone 60 s (150 s fridge and propane); the hub's screen 5 min; the hub's history 2–15 min per device | Different "stale" on different screens | The hub sends each reading's schedule (`freshS`: e.g. battery 15 s watching, 11 min idle), not a fixed age; Juno compares it with the reading's age, so it stays right however old the snapshot | after 5 | **Done** 2026-12-14: firmware `lib/core/readings` (native tests) decides it; the hub's screen, alerts and snapshot use it; Juno shows the snapshot's answer (its own logic only for a hub that sends none) |
| 10 | **Obsolete with the old path:** `LocalPresence` (hides false "silent" alerts from when the phone held a device), the phone reading Starlink itself (`SpaceBeam`), the direct-device layer (`VanBLE`'s device code) | The phone no longer talks to devices | Delete | 6 | Open |
| 11 | **The server numbers settings versions** itself and ignores the hub's copy | A remote edit can lose to a newer edit on the hub | The server keeps the hub's copy; the hub's version wins | when remote edits exist | **Done** 2026-12-14 (with #5): the hub reports its settings to the server after `welcome` and on any change; the server keeps that copy (unless a newer edit is waiting for the hub), passes it to Juno, and `PUT /settings` merges into it instead of replacing it |

### 9.2 Order

1. **#2**, the heater limits (quick; a standing rule).
2. **Phase 5**, the watch on the hub: closes #1 and #3.
3. **#7–9**: the hub works out display values (battery time left and state, fridge state, freshness)
   once and sends them in its snapshot; the phone, the watch and the hub's screen show them.
4. **#4 and #5**: fridge history and alert read state from the hub.
5. **Phase 6**, delete the old path: closes #6 and #10.
