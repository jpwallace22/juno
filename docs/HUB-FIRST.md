# Hub as the source of truth: plan

Draft 2 · 2026-12-09 · status: **plan, not started**

Today Juno reads every device itself over Bluetooth and only uses the hub (through the server) when
it's away from the van. This plan makes the hub the only thing that talks to the devices. The phone,
the watch, the server and (later) the hub's own screen all get the van from the hub.

When the hub is down, the makers' apps are the backup. Juno keeps no direct-Bluetooth fallback.

This plan replaces these parts of `HUB.md`: the per-card source choice (§3.2, §9.1), the planned LAN
link (§5.10), the `have`/`want` fill-in mode (§5.3) and phase 5b. Everything else there still holds.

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
  HUB -.->|"in-process (later)"| SCREEN[Hub screen]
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
| Hub screen (later) | In-process | — | — |

## 2. What the hub does with the battery and heater

These two take one connection at a time, so who holds them decides whether the makers' apps work.

| Mode | When | Battery + heater |
|---|---|---|
| **Watching** | Juno is open on the phone or watch (BLE or remote), or the hub screen is awake (later) | Held, read every 5 s. Commands go straight out on the open connection |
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

One custom primary service, advertised by the hub under the name `Juno Hub`. UUIDs are 128-bit and
are assigned in phase 1 and recorded here.

| Characteristic | Properties | Max value | Use |
|---|---|---|---|
| `rx` | Write, write without response | 512 B per write (one chunk) | App → hub messages (§3.4), chunked (§3.2) |
| `tx` | Notify | One chunk per notification (negotiated MTU − 3) | Hub → app messages (§3.4), chunked |
| `glance` | Read | ~32 B | Compact binary summary (§3.3). No session, no token |

- **Connections:** up to 2 app clients at once (phone + watch) on top of the hub's own 2 device
  connections. NimBLE's connection limit goes to 6 in the build flags.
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
| 29 | 1 | Unread alerts | count, capped at 255 |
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

### 3.6 Settings (owned by the hub)

Kept in the hub's flash (NVS), versioned with `v`. Each change bumps `v`.

| Field | Type | Meaning |
|---|---|---|
| `propaneSensor` | string | Which Mopeka sensor is the tank |
| `propaneFullMM` | integer | Level of a full tank (mm); propane % is computed on the hub |
| `tz` | string | POSIX timezone, for the hub's clock and day boundaries |
| `rules` | list | Each rule's `on` and threshold (`HUB.md` §5.6, §8.8) |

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
the van.

```mermaid
flowchart LR
  P1[1 BLE service<br/>+ framing] --> P2[2 Modes<br/>+ settings]
  P2 --> P3[3 HubLink<br/>behind a flag]
  P3 --> P4[4 Heater + settings<br/>via HubLink]
  P4 --> P5[5 Watch<br/>+ complication]
  P5 --> P6[6 Cut over<br/>and delete]
  P6 -.-> P7[7 In-van alerts<br/>optional]
```

| # | What | Done when |
|---|---|---|
| 1 | **Hub BLE service + framing** (firmware; native tests for framing and the router) | A Mac test client (Go probe) connects, sends `hello`, receives `snap` every 5 s |
| 2 | **Modes** (watching / idle) and settings on the hub | Console shows the battery/heater held while a client watches and visited every 5 min otherwise; with Juno closed, the makers' apps connect between visits |
| 3 | **`HubLink` in the app** with both transports, behind a debug flag, next to the old code | In the van, every card fills from the hub over BLE; walking out of range switches to the server (with Starlink on) |
| 4 | **Heater control and settings through `HubLink`** | Heater on/off/mode/temp from the phone via the hub over BLE, with the ack read back |
| 5 | **Watch on `HubLink`** (BLE in the van, `/snapshot` + `POST /cmd` away) + complication | In the van with the phone in airplane mode, and away with Starlink on, the watch app and complication update and the heater responds |
| 6 | **Cut over and delete** the direct paths (app, watch, JunoKit decoders), update `HUB.md` | A week in the van on the hub only; the app no longer requests Bluetooth access to any device but the hub |
| 7 | *(optional)* **Alerts in the van without the paid program:** iOS wakes Juno in the background for the hub's BLE `event` notifications and shows a local notification | A "fridge warm" event reaches the phone's lock screen in the van |
| — | Hub screen (Waveshare port) reads the same state in-process | Separate plan when the board arrives |

## 6. Risks

| Risk | Plan |
|---|---|
| **The hub is now the single point of failure** | You've accepted this (the makers' apps are the backup). OTA rollback and the watchdog already exist; the app shows "Hub not reachable · last seen …" clearly instead of blank cards |
| **Radio and memory load:** Wi-Fi + TLS + BLE central (scan + 2 links) + BLE peripheral (2 clients) | Measure free internal heap and scan gaps in phase 1 (`heapLowKB` is already reported). The S3 had 158 KB free with Wi-Fi, 107 KB with TLS |
| **Bluetooth range from the hub to the phone or watch** in the far end of the van | Check RSSI in phase 1 from the bed, the driver's seat and outside the door |
| **Losing per-device control:** today, if the hub is wedged, the app still works | Accepted. Juno shows the hub's state; the makers' apps take over |
| **Heater command latency** through an extra hop | Held connection while watching, so a command is one BLE write on each side; measure in phase 4 |

## 7. Decisions

- **2026-12-09: idle visits every 5 min** (was 60 s). 5× fewer heater connections; battery/heater
  history at 5-min steps (broadcast devices stay per-minute); changes noticed up to 5 min late while
  nobody watches.
- **2026-12-09: no per-device on/off for the hub's connections.** Per-card configuration comes later
  with configurable notifications.
- Everything else above (UUIDs, framing, `glance` layout, the `POST /cmd` timeout, `HubLink`'s switch
  timings) is a default unless you say otherwise.
