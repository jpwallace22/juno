# Juno Hub: system design

Draft 5 · 2026-12-18 · status: **built and running in the van (§15).** One hub, the Waveshare 7″.

The hub is an ESP32 that lives in the van. It reads every device all the time. When you switch Starlink
on, it connects to a small cloud server so Juno can see and control the van from anywhere, and the
server sends Juno's push notifications (`NOTIFICATIONS.md`).

> The hub is the only thing that talks to the devices; Juno and the watch talk to the hub, over
> Bluetooth in the van and through the server away from it (`HUB-FIRST.md`, done).

---

## 1. Principles

1. **Starlink is off most of the time.** You switch it on only when you want remote access. The hub's
   normal state is "no internet", and everything is designed around that.
2. **Software never limits a device.** The hub and server pass commands straight through, exactly as
   Juno sends them. No run limits, preconditions, guards or rate limits. The heater has its own safeties.
3. **The hub is the source.** It's the only thing that reads the devices and decides what a reading
   means; Juno, the watch and the hub's screen show what it says (§3.2).
4. **Remote means nobody's at the van.** Only your apps exist, so while you're viewing remotely the
   hub can hold the battery and heater connections freely.
5. **Free to run.** Free Cloudflare tier. Push is Juno's own, through Apple (the paid developer
   program). No third-party push apps.

**Non-goals:** cloud history and charts, hours of live viewing, controlling anything but the heater and (planned, `internal/FAN-PLAN.md`) the roof fan,
more than one user or van.

---

## 2. Facts the design rests on

| Fact | Number | Source / status |
|---|---|---|
| Hub board | Waveshare ESP32-S3-Touch-LCD-7: ESP32-S3N16R8, 16 MB flash, 8 MB octal PSRAM | Waveshare wiki (§4) |
| House battery | Redodo 12 V 280 Ah ≈ **3.58 kWh** | DEVICES.local.md |
| Starlink Mini draw | 20–40 W typical, 15 W idle | Starlink support |
| Starlink inbound | CGNAT, every inbound port blocked; the hub must dial out | Third-party, consistent everywhere |
| Starlink idle-TCP timeout | **Unknown.** Reports of long TCP connections dropping when the public IP changes on a satellite handover | Forum reports → measure |
| ESP32-S3 radio | One 2.4 GHz radio shared by Wi-Fi and BLE through time slicing; Espressif advises default power-save settings | Espressif coexistence guide |
| ESP32-S3 power | Modem sleep 10–32 mA, Wi-Fi RX ~60–90 mA, TX peaks 280–340 mA. No published figure for Wi-Fi plus continuous BLE scan | Espressif docs, vendor tables → measure |
| NimBLE | Up to 9 BLE connections; the prebuilt Arduino SDK caps it at 3. The hub's builds set 5 (and 7 controller activities) | Espressif multi-connection guide; `platformio.ini` |
| TLS on ESP32 | ~38–42 KB internal heap per connection | ESP-IDF mbedTLS docs |
| Cloudflare free plan | 100k Durable Object (DO) requests/day; 13,000 GB-s/day (≈ 28 h of one object awake); 100k SQLite rows written/day; 5 GB | Cloudflare DO pricing |
| Cloudflare WebSockets | Incoming messages billed 20:1; outgoing messages and protocol pings free; hibernated objects aren't billed | Cloudflare DO pricing |
| Free Apple account | No push capability; local notifications and widgets work | Apple forums |
| WidgetKit budget | ~40–70 refreshes/day for a widget you look at often | Apple WWDC21 |
| Redodo, Velit | One GATT connection at a time | Juno RESEARCH.md |
| Fan (coming) | A VanTurtle fan module running our own custom firmware; two-way over BLE (status and commands), so it takes a connection like the heater | The user, 2026-12-13 |
| Fan | MaxxAir MaxxFan Deluxe **7500K**: motorized lid, 10 speeds, air in/out, own thermostat, keypad and infrared remote. Plan: `internal/FAN-PLAN.md` | The user, 2026-12-23 |
| Fan board | VanTurtle **Smart Controller** (ESP32-C3, 4 MB flash), ordered **without firmware**, so it isn't locked. Flashed over its UART pins with a 3.3 V USB-to-serial adapter, which the user has (never 5 V); hold CALIBRATE while powering up for download mode. It presses the MaxxAir's buttons through optocouplers and measures the fan's voltage and current (INA226) | The user, 2026-12-23; [VanTurtle's custom firmware spec](https://vanturtle.com/vtsc-docs/custom-firmware-specification/) |
| Fan board, checked | Blank and unlocked as delivered (secure boot and flash encryption off). Name on the van Wi-Fi: `junofan.local`. INA226 power sensor at I2C address **0x44** (VanTurtle doesn't document it). Adapter: CP2102N; keep it at 115200 baud (faster dropped) | Read from the board, 2026-12-23 |
| Fan cable | Short-plug Ethernet with all 8 conductors, about 1 m. **Not here yet** (2026-12-23): the board can be flashed without it, but no button press can be tested | The user; VanTurtle's install guide |
| Connections while watching | Up to 5: battery, heater, fan, Juno on the phone, Juno on the watch. Solar, propane and fridge are broadcasts and use none | Derived |
| Shelly BLU H&T | Broadcasts every 60 s | Juno |
| Toolchain | PlatformIO with pioarduino 55.03.313 (Arduino core 3.3 on ESP-IDF 5.5) | `platformio.ini` |

**What this means**
- With Starlink off, **the hub has to remember** what happened, so switching Starlink on shows you the
  whole picture, not just "now".
- The hub runs 24/7, so **its own draw matters**. It should idle the Wi-Fi radio while the Starlink
  network isn't there.
- Data is close to free (§10). Power is spent on Starlink, which you control.

---

## 3. Architecture

```mermaid
flowchart LR
  subgraph VAN
    VIC[Victron solar] -->|broadcast| HUB
    MOP[Mopeka propane] -->|broadcast| HUB
    SHE[Shelly fridge] -->|broadcast| HUB
    RED[Redodo battery] <-->|GATT| HUB
    VEL[Velit heater] <-->|GATT| HUB
    HUB -->|"HTTP gRPC-Web"| DISH["Starlink Mini<br/>(off most of the time)"]
    HUB["Hub (ESP32-S3, 7-inch screen)<br/>7-day history · problems · logs"]
    JIV["Juno and the watch<br/>in the van"]
    HUB <-->|"BLE (Juno service)"| JIV
  end
  subgraph CLOUD["Cloudflare"]
    W["Worker<br/>/hub · /app · /snapshot<br/>/history · /settings · /cmd · /logs"]
    DO[("Durable Object van<br/>latest · history · settings · problems · logs")]
    W --- DO
  end
  subgraph YOU
    APP[Juno away from the van]
    APNS["Apple push<br/>(notifications)"]
  end
  HUB ==>|"wss, outbound, only while Starlink is on"| W
  APP <-->|"wss /app + HTTPS"| W
  DO --> APNS
```

1. **The hub dials out**, over one TLS WebSocket, whenever the Starlink network is up. Commands come
   back down the same socket.
2. **The hub is offline-first.** It keeps reading, records 7 days of history and queues problem changes
   and log lines. When Starlink comes on, it uploads what the server missed.
3. **The server is a relay plus memory.** It holds the latest snapshot, recent history, the hub's
   settings, the problems it has notified and the logs. It makes no device decisions.
4. **One message format end to end.** Hub, server and app share one JSON schema (§8); over Bluetooth in
   the van the hub sends Juno the same messages (`HUB-FIRST.md` §3.4).

### 3.1 Scenario A: away from the van

```mermaid
sequenceDiagram
  actor You
  participant Dish as Starlink Mini
  participant Hub
  participant Srv as Server
  participant App as Juno (away)
  You->>Dish: switch on
  Note over Dish: cold boot to online ~2–5 min (measure)
  Hub->>Hub: SSID scan (once a minute) finds it
  Hub->>Srv: join Wi-Fi, TLS WebSocket, hello
  Srv-->>Hub: welcome (what it already has)
  Hub->>Srv: backfill history, queued problems and logs
  App->>Srv: open /app
  Srv-->>App: state (last snapshot)
  Srv->>Hub: live on
  loop every 5 s while Juno is open
    Hub->>Srv: snap
    Srv-->>App: snap
  end
  App->>Srv: cmd (heater)
  Srv->>Hub: cmd
  Hub-->>Srv: ack (state read back)
  Srv-->>App: ack
  App--xSrv: close Juno
  Note over Srv: 30 s later
  Srv->>Hub: live off
  You->>Dish: switch off
  Hub->>Hub: SSID gone, Wi-Fi off, keep recording
```

### 3.2 In the van

Juno and the watch read the hub over Bluetooth (`HUB-FIRST.md` §3): every card comes from the hub,
the same snapshot as away. When the hub isn't heard over Bluetooth for 10 s, or Juno is away from the
van, it reads through the server. The phone and watch talk to no other device.

---

## 4. Hub hardware and install

**Installed in the van.** It replaced the first hub, a bare ESP32-S3 dev board (retired 2026-12-17).

| Part | What | Notes |
|---|---|---|
| Hub + screen | Waveshare ESP32-S3-Touch-LCD-7 (800×480 IPS, 5-point capacitive touch, ESP32-S3N16R8) | The hub |
| CO₂ | SCD41 module (ACEIRMC), I2C 0x62, pin header | CO₂ + temperature + humidity |
| Tilt / motion | HiLetgo GY-521 (MPU-6050), I2C 0x68, pin header | Levelling and "van moved" |

**Board facts** (Waveshare wiki and mechanical drawing):
- **Power:** USB-C, 5 V only, ~450 mA with the backlight on. No 12 V input: keep the fused feed (2 A) from
  the battery bus through a quality low-draw 12 V → 5 V USB-C buck, on an always-on circuit separate
  from Starlink's.
- **Size:** glass 192.96 × 110.76 mm, ~8.5 mm deep. Wall-mounted with no enclosure. 4× M3 brass inserts on the frame,
  126.2 mm apart horizontally. Hold it by the glass edge and the inserts, never the board.
- **Clearances:** the USB-C ports face left on the back. The orange touch ribbon wraps over the top
  edge, so the mount needs room above it.
- **Backlight is on/off only** (through the CH422G expander; dimming exists only on the 7B). At night:
  dark UI, screen off after ~30 s, tap to wake (touch keeps working with the backlight off).
- **Rated 0–65 °C.** The van goes below 0 when empty in winter: expect a slow or blank LCD until it
  warms; the hub keeps running. Chip temperature stays in the health data.
- **I2C socket (H1, board V1.2):** VCC, GND, SDA (GPIO8), SCL (GPIO9), PH2.0 4-pin. VCC is 3.3 V from the
  factory (selector H2 is a zero-ohm link on its 3V3 position; the bare pads are 5V). The same bus carries
  the GT911 touch controller (0x5D) and the CH422G expander (answers on 0x20–0x27 and 0x30–0x3F).
- **Onboard extras:** microSD (SPI, CS on the expander), RS485, CAN (shares GPIO19/20 with the native
  USB port; the other USB-C port still flashes), I2C header, UART.

**Firmware risks to handle in the port:**
- **Screen drift.** Heavy Wi-Fi/BLE traffic can make an S3 RGB panel slide. Needs bounce buffers, a 64-byte
  data cache line and code running from PSRAM ([Espressif FAQ][lcd-faq]). These are build-time settings,
  so likely pioarduino's `custom_sdkconfig` rather than the prebuilt Arduino core. Redraw every few
  seconds, not constantly; blank the screen during an OTA write.
- **Internal RAM.** Wi-Fi (~75 KB measured), NimBLE, TLS and the bounce buffers share it. Watch `heapLowKB`
  from the first boot.
- **Bluetooth range.** The antenna faces the wall once mounted: check per-device RSSI in the Hub sheet
  before fixing the mount.

**Sensors** (same I2C bus as the GT911 touch controller; no address clashes):
- **SCD41:** on a short lead beside the board on the wall, opening facing the room, a few cm from the
  board's heat. Doesn't need airflow, but needs a short path to room air (no sealed pocket). Feed it the
  ambient pressure (from the heater's altitude) or it reads wrong in the mountains. Self-calibration
  assumes fresh air (~400 ppm) every few days, with the sensor powered continuously.
- **MPU-6050:** screwed solid to the wall behind or beside the board (it must move with the van, not wobble on its wires). "Set level" calibrates once,
  parked level. Its zero point drifts with temperature, so the hub corrects it with the chip's own
  temperature sensor. Motion interrupt for "van moved". Until it's in, the propane sensor's tilt
  (1/1024 g steps, ±7°) can stand in, re-zeroed after each tank swap.

**Placement:** central, outside metal cabinets. The propane sensor under the tank is the hardest to
reach. **Strain relief** on the USB cable.

[lcd-faq]: https://docs.espressif.com/projects/esp-faq/en/latest/software-framework/peripherals/lcd.html

---

## 5. Hub firmware

### 5.1 Stack

- **PlatformIO + Arduino on ESP-IDF 5** (the pioarduino platform, Arduino core 3.x). The installed
  platform was Arduino 2.0.17 on IDF 4.4. Version 3.x has newer coexistence, NimBLE and TLS bundles.
  Uses pioarduino 55.03.313 (Arduino 3.3, IDF 5.5), which needs PlatformIO ≥ 6.2 (upgraded with Homebrew).
- **Libraries:**
  - NimBLE-Arduino (BLE central).
  - ESP-IDF `esp_websocket_client` (TLS, ping and auto-reconnect built in).
  - `esp_crt_bundle` (validates the server certificate).
  - mbedTLS AES (Victron).
  - ArduinoJson.
  - NVS (settings).
- **Partitions (16 MB):** the framework's default: two 6.25 MB OTA app slots, NVS, a data partition and
  a core dump. Rollback if a new build can't boot.

### 5.2 Tasks

| Task | Core | Does |
|---|---|---|
| Wi-Fi + lwIP | 0 | System |
| NimBLE host | 1 | Espressif advises Wi-Fi and the BLE host on different cores |
| `scanner` | callbacks | Passive, continuous scan; MAC allowlist; decode Victron, Mopeka, BTHome |
| `gatt` | 1 | The only task that opens connections: battery reads, heater status/sensors, heater commands |
| `starlink` | 1 | While the dish is reachable: status each minute (every 5 s while watching), history every 15 min (gRPC-Web on the dish's local address) |
| `net` | 1 | Watches for the Starlink SSID; Wi-Fi on/off; server WebSocket, backfill, live stream, commands |
| `problems` | loop | Every 5 s: the notification checks (the problem catalogue, §5.6) |
| `console` | 1 | Development commands (§5.12) over USB serial, and over the van Wi-Fi at `junohub.local` port 23 |

All readings go into one **state store** (per device: reading, `heard_at`, RSSI, sequence number),
guarded by a mutex. The problem checks, `net` and the screen read it.

```mermaid
flowchart LR
  SCAN[scanner] --> STORE[(State store)]
  GATT[gatt] --> STORE
  STAR[starlink] --> STORE
  STORE --> PROB[problems]
  STORE --> HIST[(7-day history<br/>PSRAM)]
  PROB --> PQ[(Problem queue<br/>PSRAM)]
  STORE --> NET[net / uplink]
  HIST --> NET
  PQ --> NET
  NET -->|cmd| GATT
  CON[console] --> GATT
  CON --> STORE
```

### 5.3 Battery and heater connections

Watching and idle (`HUB-FIRST.md` §2):

| Mode | When | Battery / heater |
|---|---|---|
| **Watching** | Juno is open on the phone or watch (Bluetooth or the server's live view), or the hub's screen is awake | Held, read every 5 s. Commands go straight out |
| **Idle** | Nobody watching, after a grace period | A visit (connect, read, disconnect) every 5 min. Feeds history, the notification checks and the snapshot |

### 5.4 Network: Starlink on or off

```mermaid
stateDiagram-v2
  [*] --> Off
  Off --> Joining: SSID seen (scan once a minute, ~100 ms)
  Joining --> Online: joined, SNTP synced
  Joining --> Off: join failed
  Online --> Connected: TLS WebSocket open, hello sent
  Connected --> Connected: backfill, beat every 15 min, snap every 5 s while live
  Connected --> Online: socket dropped (retry 1, 2, 4… 60 s)
  Online --> Off: SSID gone
  Connected --> Off: SSID gone
  Online --> Online: server unreachable 10 min, restart Wi-Fi
```

- **Off (normal):** Wi-Fi radio off, BLE scanning only. Once a minute, a quick Wi-Fi scan for the
  Starlink SSID, so the hub doesn't hold the radio on for nothing. The interval is a setting; joining
  quickly doesn't matter.
- **Connected:** `hello`, then backfill since what the server already has, then queued problem changes
  and log lines.
  Heartbeat (`beat`) every 15 min; ping every 60 s. Live stream when told.
- **SSID gone:** close everything and go back to Off. Nothing is lost; history, problems and logs keep
  accumulating.

### 5.5 History on the hub

- One sample per minute for **7 days** in PSRAM, so a week without Starlink still uploads in full:
  - battery SOC, volts, amps;
  - solar W and yield;
  - fridge °F;
  - propane %;
  - heater state and room temp.
- Size: ~270 KB of PSRAM measured (planned ≤ 480 KB), out of 8 MB.
- **Problem changes and log lines** queue in PSRAM, timestamped when they happened.
- Fridge 24 h low/high, the day series and the other derived values are computed here, so every screen
  matches.
- Kept in RAM (no flash wear). After a restart the hub restores its history from the server (`histReq`,
  §8.1), and every minute goes to the server as it's recorded.

### 5.6 Problems (notifications)

The hub decides what's wrong. Its problem catalogue (`firmware/lib/core/src/problem_catalog.cpp`: every
notification, grouped by device) is checked every 5 s, Starlink or not, and each start, clear and
reminder is queued for the server, which pushes it. Problems never act on devices. What each one is and
when it fires: `NOTIFICATIONS.md`; how it's built: `NOTIFICATIONS-PLAN.md`.

### 5.7 Commands

- The server forwards each command from Juno, and the hub sends the matching Velit frames (the same
  frames the app uses). **No checks or limits are added.**
- The ack reports the heater state read back afterwards, so Juno shows what actually happened.
- Only the commands Juno already has exist (heater on/off, mode, temperature, gear; fields in §8.3).
  The internet has no general-purpose BLE access.

```mermaid
sequenceDiagram
  participant Srv as Server
  participant Up as Hub uplink
  participant G as gatt
  participant H as Heater
  Srv->>Up: cmd (id, heater)
  Note over Up: queued, runs outside the socket callback
  Up->>G: run command
  G->>H: read status (before)
  alt already in the asked state
    G-->>Up: done, nothing sent
  else
    G->>H: Velit frame(s): on/off or mode, then temp, then gear
    loop once a second, up to 8 s
      G->>H: read status
    end
  end
  G-->>Up: result + state read back
  Up->>Srv: ack (id, ok, why, heater)
```

### 5.8 Reliability

- Task watchdog on every task.
- If Wi-Fi joined but the server is unreachable for 10 min, restart Wi-Fi.
- **Health** (sent in `hello` and heartbeats): reset reason, uptime, minimum free internal heap, chip °C,
  Wi-Fi RSSI, BLE RSSI per device, firmware version.
- Brownouts (e.g. heater glow plug and Starlink starting together) show up as a reset reason.

### 5.9 Config and secrets

- `firmware/include/secrets.h` (gitignored): Starlink SSID and password, Victron key, device MACs, hub
  token, server host.
- NVS: the hub's settings (§8.8).
- The ESP32 sees real MAC addresses, so propane needs no SYNC claiming. The full mark is set on the hub
  (console `propane full`).

### 5.10 Local link (Juno in the van)

Not built. The planned LAN WebSocket (`junohub.local`, `have`/`want`) is replaced by the hub's BLE
service in `HUB-FIRST.md` §3, because Wi-Fi exists only while Starlink is on. The hub does announce
`junohub.local` over mDNS while on Wi-Fi, for the console and over-the-air updates.

### 5.11 Updates

1. USB at the desk.
2. Over the van Wi-Fi (ArduinoOTA, password protected, ~100 s). A new build must prove itself by
   reaching the server, or it rolls back (build notes).
3. Later, maybe: pull a signed build from the server while Starlink is on.

### 5.12 Console

Over USB serial, or the van Wi-Fi at `junohub.local` port 23 (the bench build: USB only). For
development; Juno never uses it.

| Command | Does |
|---|---|
| `visit` | Read the battery and heater now |
| `heater on [manual]` | Start (thermostat mode unless `manual`) |
| `heater off` | Stop |
| `heater mode thermo` / `manual` | Switch mode |
| `heater temp N` | Set temperature, in the heater's unit |
| `heater gear N` | Set gear (manual mode) |
| `dish` | Read Starlink now |
| `history [n]` | Last n per-minute samples (default 10) |
| `log gatt on` / `off` | Show each GATT step |
| `log bthome on` / `off` | Show every BTHome (fridge-type) broadcast |
| `test watchdog` | Freeze the loop to prove the watchdog restarts the hub |
| `report` | Print the status report now |
| `clients` | Juno apps connected over Bluetooth: signed in or not, live, MTU, signal, connected for |
| `screen` | Draws, draw time, bytes copied, screen task stack and LVGL memory since the last reset |
| `screen reset` | Start the screen measurements over |
| `mode` | Watching or idle (and in grace), who is watching (server live view, a Bluetooth client, the screen), and whether the battery and heater are held |
| `problems` | Active problems; `problem kinds`: the catalogue |
| `problem raise` / `clear` / `release KEY` | Test a notification on demand, in its real wording: raise or clear it, then release it back to its check |
| `screen page NAME` | Show a page, as a tap would (`dashboard`, `heater`, `fan`, `level`, `settings`, `notifications`) |
| `restart` | Restart the hub |
| `idle` | Screen off and skip the grace, so the hub goes idle at once unless a client is watching (for testing) |
| `settings` | Show the hub's settings (JSON, with its version) |
| `propane full [mm]` | Set the tank's full mark: with no number, the hub's current confident reading ("set as full" after a refill) |
| `propane sensor ID` | Which Mopeka sensor is the tank (its 6-hex-digit ID) |
| `touch hold X Y MS` | A finger held on the screen there, to test a button |
| `touch log on` / `off` | Print where each touch lands (and which ones only woke the screen) |
| `screen stress N` | Redraw the whole screen every 100 ms for N s: the worst case, for checking drift |

In the bench build, the heater commands change the mock heater and `visit` does nothing.

---

## 6. Power

| | Draw at 12 V | Per day | % of 3.58 kWh |
|---|---|---|---|
| **Hub, Starlink off** (BLE scan, Wi-Fi off, SSID check every 60 s) | ~0.3–0.5 W (estimate) | 7–12 Wh | **0.2–0.3 %** |
| Hub, Starlink on (Wi-Fi connected) | ~0.5–0.8 W (estimate) | — | — |
| Starlink Mini | 15–40 W | — | ~0.4–1.1 % **per hour** on |

- The hub's numbers are estimates; Phase 0 measures them with a USB power meter.
- Continuous BLE scanning is the default, because the Shelly speaks only once a minute. Scanning at
  50 % would save ~3 Wh/day and lose fridge readings.
- Starlink power is entirely your switch. The design adds nothing that turns it on or off.

---

## 7. Server (Cloudflare Worker + one Durable Object)

### 7.1 Endpoints

Every request carries `Authorization: Bearer <token>`. A wrong or missing token gets `401`; an unknown
path `404`.

| Method and path | Token | Request | Response |
|---|---|---|---|
| `GET /hub` (WebSocket upgrade) | hub | — | The hub's socket (§8.1, §8.2). A newer hub socket replaces an older one (closed with 4000 "replaced") |
| `GET /app` (WebSocket upgrade) | app | — | Juno's remote socket (§8.3, §8.4). Opening it sends `live` on to the hub |
| `GET /snapshot` | app | — | `snapshot` (§8.5, or null), `at` (snapshot time), `lastSeen`, `hubOnline` (bool), `health` (§8.6) |
| `GET /history` | app | `since` = Unix minute (default 0) | `rows`: history rows (§8.7) after `since`, oldest first, at most 7 days' worth |
| `PUT /settings` | app | JSON object of settings fields (§8.8) | `v`: the new version. **Merged** into the hub's copy (other settings kept), stored, and sent to the hub now or on its next connect |
| `POST /cmd` | app | `{id?, heater}` or `{id?, fan}` (the command, as over the WebSocket) | The hub's `ack` (`id`, `ok`, `why`, `heater` read back), after up to 20 s. `van-offline` at once if the hub isn't connected; `no-answer` if it doesn't answer in time. For the watch: watchOS allows no WebSockets |

A non-WebSocket request to `/hub` or `/app` gets `426`; a body that isn't JSON on `/settings` or `/cmd` (or `/cmd` without `heater` or `fan`) gets `400`.

### 7.2 Durable Object `van`

```mermaid
erDiagram
  kv {
    text key PK "snapshot, snapshotAt, lastSeen, health, hub, settings"
    text value "JSON"
  }
  history {
    int minute PK "Unix minute"
    text row "JSON history row (§8.7)"
  }
```

- **Retention:** history 30 days (by the newest row); logs and health 14 days (at most 50,000 lines).
- **Snapshot writes:** every `beat`; live `snap`s at most once a minute.
- **Sockets** use the hibernation API; hub pings are free protocol pings.
- **Live switch:** first app socket opens → `live` on to the hub (also sent when the hub reconnects
  while apps are open). Last one closes → an alarm 30 s later sends `live` off.
- **Commands:** relayed to the hub with their id, unchanged. If the hub isn't connected (Starlink off),
  Juno gets an `ack` with `van-offline` and `lastSeen` at once. Nothing queues, so a command never
  fires hours later.
- **Problem changes and log lines** carry ids per hub boot, and `welcome` says how far the server has, so
  a reconnect doesn't send them twice.
- **Last seen:** updated on every hub message (written at most once a minute) and shown in Juno. No
  "offline" alerts, because offline is normal.
- **Push:** each problem change goes to the phones through Apple (`NOTIFICATIONS-PLAN.md`).

### 7.3 Quota check (free plan)

| Item | Typical day with Starlink on 2 h | Free limit |
|---|---|---|
| DO requests | Backfill + 8 beats + 1 h live (~36) + app HTTP (~100) ≈ 200 | 100,000 |
| Rows written | History backfill ~1,440 + problems + logs + beats ≈ 1,700 | 100,000 |
| Duration | Hibernated except while messages arrive | 13,000 GB-s |

Backfill is written as 1 row per hour of samples (24 rows/day), not 1 per minute, so even a week's
upload is ~170 rows.

---

## 8. Messages

JSON text frames over the WebSockets. Every message has a type in `t`. Times are Unix seconds from the
hub's clock (SNTP when online; otherwise the last synced time plus uptime) unless named otherwise.
JunoKit decodes these as `ServerMessage`, `VanSnapshot` and `HubHealth`; its `hub-snap.json` fixture is
what the firmware produces.

### 8.1 Hub → server

| `t` | Fields | When |
|---|---|---|
| `hello` | `boot` (random id per hub start), `fw`, `reset` (reason), `up` (s), `cfg` (settings version), `h` (§8.6) | On every connect |
| `hist` | `rows` (§8.7) | Backfill after `welcome`, in batches, only rows newer than the server has |
| `problems` | `changes`: id, episode, type (started, cleared, reminder), key, title, tap, level, text, at, `late` | Problem changes for notifications (docs/NOTIFICATIONS-PLAN.md), queued while offline; an episode that came and went while offline isn't sent |
| `problemKinds` | `kinds`: key, title, level, tap | The notification catalogue, once per connection (Juno's switches) |
| `log` | `lines`: [id (per boot), at, level, text] | Log lines (connections, failed visits, commands, restarts, updates, warnings), queued while offline |
| `histReq` | `after`, `before` (epoch minutes), `max` | Once a boot after `welcome`: restoring its history (rows older than its oldest), a page at a time |
| `beat` | `at`, `s` (§8.5), `h` | Every 15 min while connected |
| `snap` | `at`, `s`, `h` | Every 5 s while live |
| `ack` | `id`, `ok`, `why` (when not ok), `heater` (state read back: `state`, `on`, `thermo`, `set`, `gear`, `fault`) | After each `cmd` |

### 8.2 Server → hub

| `t` | Fields | When |
|---|---|---|
| `welcome` | `histUpTo` (newest history minute held), `cfg`, `logsUpTo` (newest log line id held for this boot), `problemsUpTo` (newest problem change id held for this boot) | Reply to `hello` |
| `settings` | `v` + settings fields (§8.8) | After `welcome` if newer than the hub's `cfg`, and on each `PUT /settings` |
| `history` | `rows` (§8.7), `more` | Reply to `histReq` (up to 240 rows; `more`: ask again after the last) |
| `day` | `bucketMin`, and `battery`, `inside`, `solar`, `fridge`: each `p` (48 points, oldest first, null unknown), `lo`, `hi` | The hub's last 24 hours (its series, lows and highs) relayed to every Juno and kept; sent to each Juno on connect |
| `live` | `on` (bool) | An app opened / 30 s after the last one closed |
| `cmd` | `id`, and `heater` (§8.9) or `fan` (§8.10) | Relayed from Juno |

### 8.3 Juno → server

| `t` | Fields | Effect |
|---|---|---|
| `cmd` | `id`, and `heater` (§8.9) or `fan` (§8.10) | Relayed to the hub unchanged; anything else Juno sends is ignored |

### 8.4 Server → Juno

| `t` | Fields | When |
|---|---|---|
| `state` | `snapshot`, `at`, `lastSeen`, `hubOnline`, `health` | On connect |
| `snap` | `at`, `s`, `h` | Each hub `beat` or `snap` |
| `hub` | `online`, `lastSeen` | The hub connected or disconnected |
| `ack` | `id`, `ok`, `why`, `heater` or `fan`; `lastSeen` with `van-offline` | Command result |

### 8.5 Snapshot

One object per card. Each has `age` in seconds since the hub heard that device (null = never). A card
is missing when the hub has never had it.

| Card | Fields |
|---|---|
| `battery` | `soc` %, `v` volts, `a` amps (+ charging), `ah` remaining, `cap` capacity Ah, `tC` cell °C, `cells` (mV each), `fault` flags, `cycles`, `health` %, `level` (`good` / `low` / `critical`) and `eta` (`k`: `full`, `steady`, `toFull`, `toEmpty`; `h` hours) |
| `solar` | `w` PV watts, `state` charge state, `yieldWh` today, `v`, `a`, `err` charger error, `loadA` |
| `heater` | `state` (Velit machine state), `on`, `thermo`, `set` set temp, `f` (true = °F), `gear`, `fault`, `room`, `v` supply volts, `alt` altitude |
| `propane` | `mm` level (trusted readings only), `mmAge`, `pct` fill and `lb` pounds left (from the hub's full mark), `level`, `q` quality, `tC`, `batV`, `tx` / `ty` tilt, `id` sensor |
| `fridge` | `f` °F, `rh` humidity %, `bat` %, `state` (`cold` / `warm` / `freezing`), `lo` / `hi` (24 h low and high: `f`, `agoS`) |
| *every card* | `freshS`: how long the reading stays fresh on the hub's schedule (readings.h); older is shown as old |
| `battery`, `solar`, `heater`, `starlink` | `warn`: a fault the device reports, worded by the hub (readings.h), e.g. "Fault 14: CO exceeded"; absent when none. Every screen shows it as is |
| `starlink` | `state` (`online`, `obstructed`, `noSignal`, `offline`, `accountIssue`; `offline` with age 0 and no numbers when the hub can't reach the dish), `latencyMs`, `upFraction`, `dishUptimeS`, `obstructedFraction`, `packetLoss`, `downlinkBps`, `powerNowW` / `AvgW` / `MinW` / `MaxW`, `dropouts` (each `cause`, `count`, `seconds`), `alert` |
| `fan` | `mode` (`off`, `vent`, `auto`, `manual`), `running` (false in Auto: standby), `speed` 0–10, `lidOpen`, `airOut`, `set` °F, `timerS` left (0 none), `timerSteps` minutes, `w` watts, `busy` (still getting there), `resyncing`, `note` (why the last request didn't happen; absent when none). Missing until the hub's `fan` setting is on |
| `air` | `co2` ppm, `tC` (the sensor's own, warmed by the board), `rh` % |
| `tilt` | `x`, `y`, `z`: the gravity vector in g, board axes. Levelling comes later |

### 8.6 Health

| Field | Meaning |
|---|---|
| `fw` | Firmware version |
| `up` | Uptime, s |
| `reset` | Last reset reason |
| `heapKB`, `heapLowKB` | Free internal RAM now, and the lowest since boot |
| `psramKB` | Free PSRAM |
| `chipC` | Chip temperature |
| `history` | Rows held |
| `wifi` | Wi-Fi RSSI |
| `rssi` | Per device kind: the last Bluetooth RSSI the hub heard |
| `confirmed` | False while a new build is still proving itself (§5.11) |
| `bench` | Present and true on the bench build (mock van data) |

### 8.7 History row

One row per minute, an array in this order; null = unknown.

| # | Value | Unit |
|---|---|---|
| 0 | Minute | Unix seconds ÷ 60 |
| 1 | Battery SOC | % |
| 2 | Battery voltage | centivolts |
| 3 | Battery current | deciamps |
| 4 | Solar power | W |
| 5 | Solar yield today | decawatt-hours |
| 6 | Fridge | deci-°F |
| 7 | Propane level | mm |
| 8 | Heater room temperature | heater's unit |
| 9 | Heater state | Velit machine state |
| 10 | Heater flags | on, thermostat |
| 11 | Dish state | as in the snapshot |
| 12 | Dish latency | ms |
| 13 | CO₂ | ppm |
| 14 | Fan speed | 0 stopped, 1–10 |
| 15 | Fan mode | 0 off, 1 vent, 2 auto, 3 manual |

Newer values go on the end, so older rows are shorter.

### 8.8 Settings

The hub owns them (`HUB-FIRST.md` §3.6): one JSON object with a version `v`, with `propaneSensor`,
`propaneFullMM`, `screenSleepMin` (0: the screen stays on), `tz`, `fan` (true: the van has the roof fan) and `notify` (the notification switches: a problem's key, false when off). The
server keeps the hub's copy; an edit from Juno away is merged into it and sent on.

### 8.9 Heater command

The `heater` object of a `cmd`, applied in this order; any combination. Nothing is limited or checked.

| Field | Type | Meaning |
|---|---|---|
| `on` | bool | Start (in the mode given by `thermostat`, default thermostat) or stop |
| `thermostat` | bool | Without `on`: switch mode |
| `temp` | integer | Set temperature, heater's unit |
| `gear` | integer | Fan gear 1–5 (manual mode) |

| `why` (when `ok` is false) | Meaning |
|---|---|
| `heater-not-responding` | No BLE answer from the heater (in use or out of range) |
| `bad command` | `heater` couldn't be read |
| `nothing to do` | No known field |
| `van-offline` | From the server: the hub isn't connected |

### 8.10 Fan command

The `fan` object of a `cmd`: a state to be in, never a button press; any combination. The hub answers as soon as
it has the request, with the fan's card (§8.5) in the `ack`; `busy` in the snapshots shows when it's done.
Examples of every message, read by the hub's, server's and Juno's tests: `firmware/test/fixtures/fan.json`.

| Field | Type | Meaning |
|---|---|---|
| `mode` | string | `off`, `vent`, `auto`, `manual` |
| `speed` | integer | 1–10; starts Manual from Off or Vent |
| `airOut` | bool | Air out, or in |
| `lidOpen` | bool | Manual |
| `set` | integer | Auto's temperature, °F |
| `timer` | integer | Minutes, Manual; 0 cancels it |
| `resync` | bool | True: Resync |

`why` when it fails: `fan-not-responding`, `bad command` (any part unreadable: none of it is done),
`nothing to do`, `van-offline`.

---

## 9. Juno (iPhone, watch, widgets)

### 9.1 Where data comes from

The hub, for everything (§3.2): over Bluetooth in the van, through the server away from it.

- iOS closes sockets in the background, so the live view away works only with Juno open. The Bluetooth
  link to the hub stays in the background, for notifications (`NOTIFICATIONS-PLAN.md` §5).
- **Cards** show each reading with its age. Heater controls send `cmd` (Bluetooth or the server) and
  show pending until the ack.
- **Hub status:** Juno asks `/snapshot` once a minute while open, for the Hub pill and sheet.

### 9.2 Glance without opening

- **Today:** the watch complication shows the hub's `glance` (`HUB-FIRST.md` §3.3), over Bluetooth in
  the van and `/snapshot` away. There is no Home Screen widget yet.
- **Planned (Phase 7):** a Home Screen widget from `/snapshot` on WidgetKit's schedule (~every 15–30 min):
  battery %, heater on/off and the reading's age.
- Neither needs the paid program. With it, they can refresh on change by push.

### 9.3 Settings (new)

- Notifications: a switch for each, grouped by device (the same switches on the hub's screen).
- Hub status: last seen, firmware, uptime, last reset reason, signal per device.

### 9.4 Usage on the phone

Remote viewing uses ~0.5 MB of cellular data per hour with Juno open. Widgets use ~1.5 MB a month.
Battery use is like any foreground app.

---

## 10. Data budget (while Starlink is on)

| Traffic | Size (with TLS/TCP/IP overhead) |
|---|---|
| Connect (TLS handshake + hello) | ~8 KB each time Starlink comes on |
| Backfill | ~15–30 KB per day Starlink was off |
| Keep-alive ping every 60 s | ~15 KB per hour on |
| Heartbeat every 15 min | ~3 KB per hour on |
| Live viewing (5 s snapshots) | ~0.5 MB per hour viewed |

A week off followed by an hour of remote viewing costs well under 1 MB.

---

## 11. Notifications

Built 2026-12-17/18: `NOTIFICATIONS.md` (what, when and how loud) and `NOTIFICATIONS-PLAN.md` (how).
The hub decides what's wrong (§5.6), the server pushes it to every phone through Apple, and with Starlink
off the hub sends it to the phone over Bluetooth, best effort.

---

## 12. Failure modes

| What breaks | What happens | What you see |
|---|---|---|
| Starlink off (normal) | Hub reads, records and queues | "Van offline · last seen …" |
| Starlink drops briefly (handover) | Socket reconnects (1, 2, 4… 60 s), then backfills the gap | Nothing, or seconds of staleness |
| Hub crashes | Watchdog reboot; the reason in the next `hello` | A quiet "Hub crashed" notification; the hub restores its history from the server |
| Hub dead | Nothing uploads | "Last seen" stays old, even with Starlink on. Hub status shows it |
| Command while offline | Server answers immediately | "Van offline" |
| BLE read fails | Retried next minute | That card's age grows |
| Cloudflare down | Hub retries; history, problems and logs keep accumulating | Remote unavailable |
| Bad firmware | Boot rollback | "Hub rebooted: rollback" |
| Clock not synced | Times run from the last sync plus uptime; the server notes the receive time | — |

---
- **2026-12-25, the hub's screen redesigned** (mockups approved the same day; `DESIGN.md`). Inside is the biggest thing on
  the dashboard; the heater and the fan are solid only while running; no coloured edges. A gear replaces the bell: Settings
  has the notifications, how long the screen stays on (`screenSleepMin`, 2 minutes unless changed, 0 for never), "Set as
  level" (two taps; the same as `tilt zero`) and the hub's uptime, Wi-Fi and firmware. The Level page draws the van leaning
  and the blocks at each tire; with a level saved but no reading it shows a dash, not "Not set". Taps, holds and slides are
  as they were (`test_screen`). LVGL's pool: at most 160 KB of 256 with every page built, on the Mac, whose pointers are
  wider. **Not yet tried on the hub:** how long the turned van takes to draw.

## 13. Security

- **TLS everywhere.** The hub validates the server certificate (`esp_crt_bundle`).
- **Two tokens** (hub and app), 256-bit random, stored as Worker secrets and in the gitignored secrets
  files. Rotate one to revoke it.
- **No inbound ports.** ArduinoOTA listens on the van LAN only, with a password.
- Notification text carries no location.

---

## 14. Repo layout

| Path | What |
|---|---|
| `Juno/`, `Watch/`, `WatchWidgets/` | iPhone app, watch app, complication (SwiftUI) |
| `JunoKit/` | Shared Swift package: the devices' reading types, `VanSnapshot`, `HubHealth`, `ServerMessage`, the hub's Bluetooth protocol; tests and the `hub-snap.json` fixture |
| `firmware/src/` | Hub: BLE, GATT visits, dish, uplink, OTA, console, problems; the screen (`display`, the pages, `ui`), `sensors`, `expander`, `i2c`. Bench only: `mock` |
| `firmware/src/fonts/`, `pictures.cpp` | The screen's fonts and the Level page's pictures, generated from `design/` (`task tokens:fonts`, `task pictures`) |
| `firmware/include/lv_conf.h` | LVGL settings (Waveshare builds) |
| `firmware/lib/juno/` | C++ device decoders (Redodo, Victron, Velit, Mopeka, BTHome, Starlink) |
| `firmware/lib/core/` | Plain C++ with no hardware calls: history, the problems and their catalogue, device table, Wi-Fi state machine, time, settings, the Bluetooth link's sessions, the screen's view model (`dashboard`) |
| `firmware/test/` | Native tests on the Mac: `test_decoders` (real captures in `test/fixtures`), `test_core` (simulated clock), `test_problems`, `test_dashboard` and the rest; `test_screen` runs the real pages (`pio test -e screen`) |
| `firmware/include/secrets.h` | Gitignored |
| `server/` | Cloudflare Worker + Durable Object (TypeScript, Wrangler, Vitest) |
| `scripts/` | Go tools: the Bluetooth probe for the Mac, `task logs`, the design tokens |
| `docs/` | This design, `HUB-FIRST.md`, `NOTIFICATIONS.md`, `NOTIFICATIONS-PLAN.md`, `DESIGN.md`, `RESEARCH.md`; `DEVICES.local.md` gitignored |

---

## 15. Phases

Each phase has a test that says it's done. I build and verify; you deploy.

| # | Phase | Done when | Status |
|---|---|---|---|
| 0 | **Measure.** Hub draw with a USB power meter (Wi-Fi off/on); RSSI per device from the mount spot; whether the Mini's SSID works for the ESP32 (2.4 GHz) | Real numbers in this doc | Partly: RSSI from the laptop spot; the hub joins the Mini's SSID. Power not measured |
| 1 | **Scanner.** Wipe, flash; Victron, Mopeka and Shelly on serial; native decoder tests from shared vectors | Serial matches Juno's cards | Done 2026-12-06 |
| 2 | **GATT.** Battery and heater background reads; heater commands from the console | Hub and phone both read all day with no errors on either | Done 2026-12-06 |
| 3 | **Offline-first.** State store, 7-day history, event queue, rules; SSID watch, Wi-Fi on/off; Starlink reads | `state` dump matches Juno; a day of history recorded with Starlink off | Done 2026-12-06, Starlink off/on tested |
| 4 | **Server + remote view.** Worker/DO, hub socket, backfill, live mode; Juno remote mode (read-only), last seen | Starlink switched on → Juno over cellular shows the van and the backfilled day | Done 2026-12-06 |
| 5 | **Remote heater.** `cmd`/`ack` | Heater on and off from cellular | Wired; tested with a test client, not yet tapped from the app |
| 5b | **In-van fill-in.** mDNS + LAN socket on the hub; per-card source in Juno; `have`/`want` | Scenario C: walk out of battery range with the heater still in range, and the battery card switches to "via hub" and back | Replaced by `HUB-FIRST.md` |
| 6 | **Alerts in Juno.** Rules from settings, events list, card badges | Each default rule shows up after a controlled test | Replaced by notifications (§11): no Alerts list |
| 7 | **Glance.** Widget + complication from `/snapshot` | The watch face shows the van away from it | Not started |
| 8 | **Hardening + OTA.** Watchdogs, rollback, ArduinoOTA, the measured ping interval | A week unattended, with Starlink cycled several times | Partly: watchdog, rollback and OTA done; ping interval and the unattended week not yet |
| 9 | **Push (paid Apple program).** APNs, time-sensitive level, action button, heater Live Activity | An alert arrives with Juno closed | Push done 2026-12-18 (`NOTIFICATIONS.md`); action button and Live Activity not built |

---

## 16. Open items

- **Cloudflare:** account exists. Needed at Phase 4: Wrangler login on this Mac, plus a hostname (a `workers.dev` subdomain or a domain on the account).
- **Mount spot:** Phase 0 tests RSSI there.

**Decided**
- 2026-12-05: Starlink is off by default and switched on by hand when remote is needed.
- 2026-12-05: Software adds no limits to any device. Commands pass straight through.
- 2026-12-05: No third-party push. APNs comes with the paid program at Phase 9.

## 17. Unknowns to measure

- Hub draw with Wi-Fi off and on (Phase 0).
- Mini boot time to online, and how quickly the hub connects after it.
- Starlink's idle-TCP timeout and how often handovers drop the socket (log during Phase 8).
- Whether the Mini's single SSID works for the ESP32, or the 2.4 GHz split is needed.
- Waveshare 7″: draw with the backlight off and on; free internal RAM with the screen running.

## Sources

- Espressif, RF coexistence (ESP32-S3): https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/coexist.html
- Espressif, current consumption (ESP32-S3): https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/current-consumption-measurement-modules.html
- ESP32-S3 power table (vendor): https://deneyapkart.org/en/docs/guc-tuketimi-esp32-s3
- Espressif, BLE multi-connection guide: https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-guides/ble/ble-multiconnection-guide.html
- Espressif, mbedTLS memory: https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/protocols/mbedtls.html
- Starlink Mini power: https://www.starlink.com/support/article/a7fe6525-5356-a837-48e6-33df176cdbc5
- Starlink band split: https://starlink.com/support/article/acb3bee4-53d9-2f4f-ca45-c21db163543c
- Starlink CGNAT: https://simetry.freshdesk.com/support/solutions/articles/154000215522-understanding-starlink-public-ip-addresses
- TCP drops on Starlink: https://forums.freebsd.org/goto/post?id=735500 , https://lists.zx2c4.com/pipermail/wireguard/2022-December/007895.html
- Cloudflare DO pricing: https://developers.cloudflare.com/durable-objects/platform/pricing/
- Cloudflare DO WebSockets: https://developers.cloudflare.com/durable-objects/best-practices/websockets
- Free account has no push: https://developer.apple.com/forums/thread/811929
- WidgetKit budget: https://developer.apple.com/documentation/widgetkit/keeping-a-widget-up-to-date

## Build notes

- **2026-12-06, Phase 1 in the van:** all five devices decoded. RSSI from the laptop spot: −59 to −77 dBm.
  Addresses are in `secrets.h` and `DEVICES.local.md`.
- **2026-12-06, Phase 2:** battery visit ~1.5 s, heater visit ~2.5 s (status + sensors). Four rounds a
  minute apart with flat heap (232 KB). Console `heater temp 67` (no change) wrote and read back.
  NimBLE logs "Update connection parameters failed" on the battery; harmless.
- **USB serial quirk:** only the first serial session after a reset shows output. Reopening the port
  toggles DTR, and the S3's ROM treats a second DTR as "enter boot mode" and halts (arduino-esp32
  #9582; maintainers: ROM behaviour, firmware can't change it). Press RESET (or unplug/replug) before
  opening `pio device monitor` again. Doesn't affect the hub when it's only on power.
- **Screen:** the small display wired to the dev board is retired; the Waveshare 7″ replaces it (§4).
- **2026-12-06, heater commands:** manual → thermostat and back, from the hub. The heater keeps reporting
  its old state for ~3 s after a command, so the hub reads status before, sends, then polls once a second
  (up to 8 s) until it changes. Both switches showed the change after 3 s (~8 s per command in total).
- **2026-12-06, Wi-Fi + console:** the hub joins the Starlink Wi-Fi (matched by name with either apostrophe,
  or by the router's address) and serves its console on `junohub.local:23`. This is
  the reliable way to watch it; USB serial only for flashing. Wi-Fi uses ~75 KB of internal heap (158 KB free).
- **2026-12-06, Phase 3:** dish read from the hub (status each minute, history every 15 min), C++ Starlink
  decoder checked against the same real captures as Swift (`vectors.json`). State store, 7-day per-minute
  history (~270 KB PSRAM), alert rules with an event queue (2,000 events, PSRAM), SNTP clock (Pacific until
  Juno sends a timezone). Console: `dish`, `history [n]`, `events [n]`. Not yet tested: Starlink switched
  off (Wi-Fi radio off, history and events keep accumulating) and back on.
- **2026-12-06, Starlink off/on test:** Starlink off ~12:51–12:58. The hub kept recording every minute
  (no gap) and rejoined on its own (first dish read 12:59), with no restart. Fixed after the test: the dish
  now shows "off" the moment Wi-Fi drops (it waited out a 3-min stale window), and old dish history is
  dropped on rejoin (the first row back showed pre-outage latency). The console now sends output in chunks
  (one packet per byte was too slow for `history`).
- **2026-12-06, long-running behaviour tested, not waited for:** history, alert rules, the event queue,
  the Wi-Fi on/off logic and the device list moved into `firmware/lib/core` (plain C++, no hardware calls)
  and are what the hub runs. The native test suite runs them on the Mac against a simulated clock (`test_core`):
  30 days of history (exactly the last 7 days kept, one row a minute, no gaps); 10,000 alerts (newest
  2,000 kept); each rule's timing and hysteresis; Starlink off for a week then on (one scan a minute,
  rejoined within a minute); a join that keeps failing; 100,000 strangers' devices (list stays at five);
  and 60 days of everything together, with a counting allocator: memory in use identical on day 2 and
  day 60 (500,752 bytes, 7 blocks). It found one real bug: 32-bit `millis()` wraps after 49.7 days, which
  would have corrupted history and alert times; all time is now 64-bit (`esp_timer`). Not covered by the
  simulation: memory inside the BLE and Wi-Fi libraries themselves. The report's "lowest" heap figure
  (and later the heartbeat) watches that on the real hub.
- **2026-12-12, Waveshare bench test** (`firmware/bringup`, a separate project: no radio, no secrets): the
  board (ESP32-S3, 16 MB flash, 8 MB PSRAM) flashes and logs over the UART1 USB-C port. SCD41 and
  MPU-6050 (a genuine one: WHO_AM_I 0x68) daisy-chained on the I2C socket both read: CO₂ with
  temperature and humidity every 5 s; acceleration totals 1.00 g at rest. Two lessons: a miswired
  GY-521 held SDA low and froze the whole bus, touch included (rewired, fine); and with Arduino 3.x's I2C
  driver, a failed register read on an absent device left later transfers failing, so probe a device's
  address before reading it. The van interior stays under 35 °C (temperature-regulated), well inside the
  board's 0–65 °C rating. The sensors are taped to the screen's metal back panel over an insulating
  layer (bare joints against it shorted the bus once, no damage). Screen confirmed: Espressif's RGB
  panel driver with the ESP32_Display_Panel board config (16 MHz pixel clock, PSRAM frame buffer,
  bounce buffers of 10 lines), backlight and LCD reset through the CH422G expander. Live tilt readings
  drew cleanly.
- **2026-12-13, `HUB-FIRST.md` phase 0 (done): the new hub on the bench.** Three builds from one
  firmware: `hub` (the old dev board, unchanged apart from two health fields), `waveshare` (the new hub
  in the van) and `bench` (the new hub with mock van data and no Wi-Fi, so no clock either, named `junohub-bench` so it never answers for the real hub over Bluetooth). Firmware 0.6.0. The SCD41 and MPU-6050
  join the snapshot as optional `air` and `tilt` cards, which the old hub never sends.
  **Screen:** LVGL 9.2 in its own task (the only code touching LVGL, under the watchdog). Three layers:
  the display (panel, LVGL, task), the page (layout; applies a view model and redraws only what
  changed), and the view model in `lib/core` (what each tile says and its tone; native-tested).
  **Measured** (console `screen`): an update redraws one or two tiles in ~40–60 ms, about 0.2 a second
  with live data; a whole-screen redraw takes ~235 ms, two-thirds of it text. Internal RAM free with
  the screen running: 137 KB (180 KB without it), lowest 112 KB; Wi-Fi, TLS and the server link
  are measured on top in phase 2, in the van (the bench has no Wi-Fi). **Lessons:** drawing straight into the frame buffer the panel is showing flickers
  once a second (each tile is visible half-drawn), so LVGL draws off-screen and the finished pixels are
  copied in. Setting a label's text or colour, even to the same value, redraws it, so the page compares
  first. Tried and rejected (each measured, none worth keeping): `-O2` (no change, +170 KB flash),
  LVGL's memory pool in internal RAM (10 % faster, 40 KB of internal RAM), the panel driver's
  cache-invalidate flag (no change), an internal-RAM draw buffer (same full-redraw time, 15 KB of
  internal RAM). 8-bit-per-pixel fonts drew 15 % faster but rendered garbled with LVGL 9.2: reverted.
  The prebuilt SDK has `CONFIG_LCD_RGB_ISR_IRAM_SAFE` off, so the screen can glitch while flash is
  written (OTA updates, saving settings). **Drift:** none seen in a 20 s `screen stress` (78
  whole-screen redraws while Bluetooth scanned).
- **2026-12-13, `HUB-FIRST.md` phase 1 (done): the Bluetooth service for Juno.** The hub is a
  peripheral and a central at once: the Juno service (`rx`, `tx`, `glance`; UUIDs in `HUB-FIRST.md`
  §3.1) alongside the scanner. Framing, the `glance` encoder and the per-client rules (the `hello`
  token gate, `live`, `cmd` refused before `hello`) are plain C++ in `lib/core`, natively tested; the
  snapshot and health JSON moved to `messages.cpp`, shared with the server uplink so both links say
  the same thing. **Test:** the Go probe (`task probe -- hub`) read `glance`, signed in, got `welcome`
  and a snapshot every 5.0 s for 30 s; MTU 517, so a ~1 KB snapshot is 3 notifications. Internal RAM:
  152 KB free with no client, 149 KB (lowest 146 KB) with one. **Lesson:** NimBLE asserts in
  `ble_svc_gap_init` (a crash loop) if the GATT server is created after scanning starts; the service
  is now registered first. **Found:** the prebuilt SDK caps NimBLE at 3 connections, and phase 2
  needs 4 (`HUB-FIRST.md` §6).
- **2026-12-13, phase 2 step 1: 5 Bluetooth connections.** `custom_sdkconfig` in `platformio.ini`
  (`CONFIG_BT_NIMBLE_MAX_CONNECTIONS=5`, `CONFIG_BT_CTRL_BLE_MAX_ACT=7`; first 4, then 5 once the fan
  was counted) makes pioarduino rebuild the framework's ESP-IDF libraries
  (a "hybrid compile"; ~10 min once, then cached in `~/.platformio`). The hub prints the limit at boot.
  Things to know: every Arduino build on the Mac must carry the same setting, or pioarduino reinstalls
  the stock framework (all three hub builds inherit it; the cache key is the setting plus PSRAM and
  memory type, so the 8 MB and 16 MB boards share it). Hybrid mode wants the partition tables inside
  the project (`partitions_8MB.csv`, `partitions_16MB.csv`, the framework's defaults copied). It leaves
  generated files in `firmware/` (`.dummy/`, `managed_components/`, `sdkconfig.*`), which are
  gitignored. Internal RAM unchanged (151 KB free on the bench).
- **2026-12-13, phase 2 step 2: touch.** The GT911 (0x5D on the shared I2C bus, product ID read at
  boot) is polled from the screen task and feeds LVGL as a pointer, ready for tappable screens. Taps
  checked against the screen: top-right 779,21, bottom-right 785,469, bottom-left 22,449, middle
  385,243 (800×480, no rotation or mirroring needed). The backlight goes off after 2 minutes without a
  touch (the board's backlight is on/off only); a touch wakes it and is swallowed, so a wake never
  presses anything. While awake the screen counts as watching (wired into the modes in step 3).
- **2026-12-13, phase 2 step 3: watching and idle.** The decision is `lib/core/modes.h` (native tests,
  including two weeks of a watcher coming and going). A watcher is a Juno client on Bluetooth, Juno's
  live view through the server, or the screen awake; when the last one leaves, 30 s of grace, then
  idle. `gatt` became a `Link` per device (its own reply semaphore and readings; the old code shared
  one, which two open links would have mixed up). Watching: each device is opened and held, read every
  5 s quietly (only failures print), retried every 15 s if a maker's app has it; heater commands go on
  the held link. Idle: both released, a visit every 5 min. The dish reads every 5 s while watching.
  **Bench test** (mock devices, so modes only): boot → watching; screen asleep at 2:00 → idle at 2:30;
  probe signs in at 2:40 → watching; probe leaves at 3:00 → idle at 3:30. Holding real devices is
  proven in the van.
- **2026-12-13, phase 2 step 4: settings on the hub.** `lib/core/hub_settings` (native tests): one JSON
  object with `v`; an edit merges the fields given and bumps `v`, the server's copy replaces it only
  when newer, unknown fields are kept. `settings.cpp` keeps it in flash (the uplink's old keys, so a
  stored copy carries over) and applies it: propane % on the screen and in `glance` uses
  `propaneFullMM`, `propaneSensor` picks the tank's Mopeka sensor by ID, `tz` sets the clock (until
  then Pacific). Juno edits over Bluetooth (`settings`, signed-in clients only); every client gets the
  whole object after `welcome` and after any change. "Set as full" is a hub action (console
  `propane full`: the hub's own reading). **Not yet:** applying the alert rules, and the server keeping
  the hub's copy (until then, a remote edit made while the hub holds newer local edits loses).
  **Bench test:** full mark 300 → mock propane 77 % on the screen and in `glance`; kept across a
  restart; the probe got `settings` after `welcome`. Set back to 250 (the estimate) before the van.
- **2026-12-13, phase 2 step 5: the new hub in the van.** Flashed the `waveshare` build over USB. It
  joined the van Wi-Fi, reached the live server over TLS, went watching at boot (screen awake), held the
  battery and heater, and read them every 5 s (server snapshot: battery 1 s old, heater 0 s); asleep,
  it went idle and released them (both advertising again). **Two hubs at once:** the server link
  dropped every 10–20 s; the old hub was still running on its own battery, and the two kept replacing
  each other's server connection (the server keeps only the newest). The tell was a 29-hour uptime on
  the console that answered at `junohub.local` (the name both hubs share). With the old hub off, the
  link held. **Memory:** with the screen, Wi-Fi, TLS and two held links, internal RAM was 45 KB free and
  12 KB at the lowest (a TLS handshake). TLS and the NimBLE host now allocate from PSRAM
  (`custom_sdkconfig`): **114 KB free, 102 KB lowest.** Also: opening the USB serial port resets this
  board; in the van, use the Wi-Fi console.
  **Done when (phase 2):** held while watching (battery 1 s old, heater 0 s, via the server); idle
  releases both; with the screen dark, the battery and heater apps both connected. Console `mode` and
  `idle` make these checks immediate instead of waiting out the screen and grace timers (`idle`
  first failed right after boot: skipping the grace by zeroing the last-watcher time only works once
  uptime passes 30 s; it's a flag now, with a test). **Later:** held reads block the main loop (~1.5 s
  of every 5 s for the heater); device I/O on its own task would keep the console and uplink snappier.
- **2026-12-13, restarts read "watchdog".** Every software restart (OTA updates, `restart`) logged
  "Hub restarted (watchdog)", a warning. The ROM's reset code showed the restart stalling until the
  chip's 1 s safety watchdog reset it: the RGB panel's DMA was still streaming from PSRAM. A shutdown
  handler now suspends the screen task and deletes the panel first: `RTC_SW_CPU_RST`, logged
  "software". (A first check over the Wi-Fi console looked like it hadn't worked: it read the event
  log before the restart. Reading the ROM's line on the serial port settled it.) Also: after a
  software restart the chip keeps the time, so events were stamped in UTC until Wi-Fi synced; the
  timezone is now applied at boot.
- **2026-12-14, audit #7–9: one answer everywhere.** `lib/core/readings` holds every rule for what a
  reading means: battery level (green from 50 %, amber below 50, red below 20) and time to full or empty
  (Juno's formula), propane level (25 / 10 %), fridge state (warm above 40 °F, freezing below 33),
  and each device's schedule for "fresh". The hub's screen, its alerts (the fridge line; the propane
  alert now uses the settings tank, not its own copy) and its snapshot use it; Juno shows the snapshot's
  `level`, `eta`, `state` and `freshS`. First attempt sent a yes/no `fresh`, which would stay "fresh"
  forever in the server's copy while Starlink is off; it sends the schedule (`freshS`) instead and Juno
  compares it with the reading's age.
- **2026-12-14, audit #4, #5, #11: fridge range and alert read state from the hub.** The fridge card
  carries the hub's 24 h low and high (from its per-minute history, recomputed each minute). Alerts'
  read and cleared state are hub settings (`alertsReadAt`, `alertsClearedAt`): Juno writes them, every
  device reads them, and `glance` counts unread alerts for real. The hub now reports its settings to
  the server (after `welcome` and on change); the server keeps that copy, sends it to each new Juno
  connection, and merges `PUT /settings` into it. Checked live: a new app connection gets the hub's
  settings right after `state`.
- **2026-12-14, passive scanning: the hub was draining the sensors' coin cells.** The fridge sensor's
  battery was dropping fast. Both coin-cell sensors (Shelly fridge, Mopeka propane) advertise as
  `ADV_IND`, and Bluetooth requires such a device to answer every scan request with a scan response;
  the hub scanned actively 100 % of the time (NimBLE only reports a scannable device after its scan
  response), so every broadcast cost each sensor an extra transmission, around the clock. (The old hub
  did the same; so did the phone while Juno was open, iOS scanning actively in the foreground; reading
  through the hub, the phone and watch no longer scan for devices.) The hub now scans passively: every
  device still comes through (broadcasts decoded, battery and heater found by address and visited);
  only the battery's and heater's names, which came in scan responses, are gone from the console
  report. The fridge's % also reads low in the cold (a coin cell's voltage drops at 35 °F).
- **2026-12-14, updates restarting as "watchdog" (fixed properly).** The shutdown handler fixed
  `restart` but 2 in 6 updates still logged "watchdog": an update writes flash for minutes, the panel's
  DMA interrupt can't run meanwhile (`CONFIG_LCD_RGB_ISR_IRAM_SAFE` off), and a panel left stuck that
  way sometimes hung the restart. `screen::stop()` now runs when an update **starts** (screen dark
  during the update; a failed update restarts to bring it back). First attempt paused the screen task
  without unregistering it from the task watchdog, so any update over 60 s reset the hub mid-upload
  ("task watchdog"); unregistered first, then 4 updates in a row all restarted as "software".
- **2026-12-13, `HUB-FIRST.md` phase 3 (built, on trial): `HubLink` in Juno.** JunoKit's
  `HubProtocol.swift` has the service UUIDs and the same framing as the hub (Swift tests mirror the C++
  ones, plus a real hub `snap` decoding as the server's). `HubBLE` finds the hub's service, signs in
  with the app token, joins chunks and hands each message to `RemoteVan.receive`, the server's own
  handler, so snapshots, health, alerts and heater acks take one path. `HubLink` picks the way:
  Bluetooth once the hub has welcomed Juno; the server's live view if no hub within 5 s or nothing
  over Bluetooth for 10 s. A switch in the Hub sheet ("Read the van through the hub") turns it on;
  then the phone stops reading the devices and the dish itself (it would fight the hub for the battery
  and heater). **Simulator** (no Bluetooth): switch on → "Via the server" after 5 s, every card live
  from the van. **On the phone (done when):** in the van every card filled from the hub over Bluetooth
  (the hub listed `phone, live, MTU 517`), and away it switched to the server. The per-card globe meant
  "through the hub", so it showed over Bluetooth too; through the hub the cards drop it and the Hub
  pill shows the way (radio waves for Bluetooth, a globe for the server).
- **2026-12-13, `HUB-FIRST.md` phase 5 (done 2026-12-14, working on the phone and watch; phase 4's
  phone heater controls through the hub confirmed with it): the watch on the hub.** `POST /cmd` on the
  server (the watch can't use WebSockets): passes the command to the hub and replies with its ack, up to
  20 s (`no-answer` after that); proven live, server → hub → heater → reply. `WatchHub`: the watch app
  talks Bluetooth to the hub in the van (`HubBLE`, client "watch"), polls `/snapshot` every 5 s away,
  sends heater commands by Bluetooth or `POST /cmd`; readings go into the watch's `VanBLE` through
  `applyRemote`, and it no longer talks to any device. Its heater controls count the hub's reach as
  connected. `GlanceBackground` replaces `BatteryBackground`: the complication reads the hub's
  `glance` (JunoKit `HubGlance`, tested against the hub's own test values) or `/snapshot`, and never
  connects to the battery (audit #1). The phone-to-watch propane hand-off is gone (audit #3).
- **Fridge:** Shelly documents a broadcast every 60 s (SBHT-203C). The hub heard 6 in 75 s, but once
  heard nothing for ~3½ min after a flash; cause unknown. `log bthome on` shows every broadcast the hub
  receives if it happens again.
- **2026-12-06, Phase 4 server:** `server/` (Cloudflare Worker + SQLite Durable Object; Bun for installs,
  Node 22 for Wrangler). Vitest runs it in the real Workers runtime: 11 tests over real WebSockets
  (auth, relay, live on/off with the alarm, hub reconnect, backfill with "has up to", event dedupe per
  boot, 30-day retention, settings to a connected or reconnecting hub). Tokens in `server/.dev.vars`,
  `secrets.h` (HUB_TOKEN) and `Secrets.swift` (serverAppToken), all gitignored.
- **2026-12-06, Phase 4 hub uplink:** `arduinoWebSockets` (TLS with 13 root CAs exported from macOS for
  Cloudflare's issuers), hello → welcome → backfill only what's missing, beat every 15 min, snap every 5 s
  while live, commands run outside the socket callback. Tested against `wrangler dev` on the Mac: the hub
  connected on its own and the server held its snapshot. Remote heater command through the server not
  yet sent (needs the user's go-ahead).
- **2026-12-06, deployed:** `juno-hub.<subdomain>.workers.dev`, set as `JUNO_SERVER` in the gitignored `.env` (user deployed; secrets set). Certificate chain:
  Let's Encrypt YE1 → Root YE, cross-signed by ISRG Root X2 (in the hub's roots). Hub connects over TLS on
  its own; free internal heap 150 → 107 KB with TLS, lowest 76 KB (handshake). Tested as Juno with
  `websocat`: state on connect, a snapshot every 5 s while watching, a set-temperature command (67, no change) acked in 3 s (the hub
  now skips waiting when the heater already shows what was asked). The heater was never turned on.
- **2026-12-06, ready to install (no more USB):**
  - Updates over Wi-Fi (the `hub-ota` environment; password in gitignored `ota.ini` and `secrets.h`).
    Tested: ~100 s, restarted, confirmed itself.
  - Rollback: Arduino's automatic "mark good at boot" is overridden; a new build is confirmed only when it
    reaches the server. On Wi-Fi for 10 min without reaching it → marked bad and restarted onto the
    previous build. If Starlink goes off before it's confirmed, it keeps running, and the next restart
    returns to the last confirmed build. Tested with a deliberately broken build
    (a test build pointed at a bad server with a 2-minute window): rolled back on its own.
    A build that crashes at boot rolls back via the bootloader.
  - Watchdog: 60 s on the main loop (slowest normal step is a ~15 s heater command; updates feed it).
    Tested with console `test watchdog`: restarted itself, reason "task watchdog".
  - Known gap for Phase 6: while Juno is open in the van it holds the battery and heater, so the hub hears
    nothing from them; left open 30+ min, the hub would raise "silent" alerts for them.
- **2026-12-06, Juno remote view + hub status:**
  - JunoKit `VanSnapshot` / `HubHealth` / `ServerMessage`, tested against a real hub message
    (`Fixtures/hub-snap.json`); the hub's snapshot now carries everything the cards show, including the
    dish summary in `Starlink.Summary` shape. Firmware 0.5.0 (sent over Wi-Fi).
  - `VanBLE.applyRemote` fills the same cards, only where the hub's reading is newer than the phone's;
    each card says "via hub". Juno goes remote when it hasn't heard any van device over Bluetooth for
    10 s (`RemoteVan` WebSocket), and back as soon as one is heard. Space Beam takes the hub's dish
    summary when the phone can't reach the dish. While watching, the hub reads the dish every 5 s.
  - Hub pill in the header (green online, yellow needs a look, grey offline; "Remote" while reading
    through it) → Hub sheet: last heard, Wi-Fi, firmware, up, last restart, memory free/lowest, chip
    temp, history, alerts, Bluetooth signal per device. Juno asks `/snapshot` once a minute for it.
  - Heater taps go through the hub when the phone doesn't have the heater; the hub's reply (the heater's
    read-back state) clears the pending UI. Path tested hub/server-side with `websocat`; not yet tapped
    from the app.
  - Simulator: the `demoEmpty` and `liveHub` launch arguments run Juno as if away from the van, against the real server.
- **2026-12-06, alerts in Juno:** the Hub pill shows unread alerts (yellow, red if any are urgent); the Hub
  sheet lists the last 30, newest first; opening it marks them read. Juno fetches new ones in its
  once-a-minute check (`/events?since=`) and takes live ones in remote mode. Juno records when the phone
  itself held the battery/heater (`LocalPresence`) and hides "Battery/Heater silent" alerts from those
  times (plus their "back"), the false alarm noted above; the proper hub-side fix comes with push.
  Unplanned restarts (crash, watchdog, brownout) are now warnings, not info.
- **2026-12-14, history survives restarts.** The hub's 7-day history was memory only, so every update
  blanked the screen's sparklines (and the apps' charts) for a day. The server already kept every
  minute (30 days, SQLite). Now, once a boot after `welcome`, the hub asks for what's older than its
  own oldest row (`histReq`, 60-row pages: a page parses into ~13 KB of internal RAM) and puts it ahead
  of the live rows (lib/core `restoreOlder`, tested). Samples count minutes since boot, now signed:
  restored rows are negative. Additive: the old hub never asks.
- **2026-12-15, compiled for speed.** The framework's defaults are for the smallest ESP32s (optimise for
  size, a small cache), inherited, never chosen. Now (waveshare and bench only): compile for speed, code
  and fonts run from PSRAM (octal, faster than the quad flash), 64-byte cache lines. Full redraw 307 →
  236 ms, steady screen cost 33 → 12 ms a second; program 2.0 → 2.4 MB of 6.25. A 64 KB data cache
  brought a full redraw to 201 ms but cost 31 KB of internal RAM (lowest free 88 → 57 KB): not taken.
  PSRAM free 6.4 → 4.2 MB (the program is mapped into it).
- **2026-12-15, page cache: taps open pages instantly.** A tap used to repaint the whole screen (~300 ms)
  in strips straight into the visible frame buffer: a visible wipe, with the page's numbers a second
  stale. Now the panel keeps three frame buffers (its maximum) as a page cache: the dashboard always in
  slot 0, other pages in slots 1–2, least recently used out. A cached page is shown at once and redrawn
  in place with current data (identical pixels don't visibly change); an uncached one is drawn
  off-screen and shown when finished (heater page: 159 ms), taps ignored meanwhile. Data is refreshed
  before a page shows. Taps only ask; the screen task switches between LVGL cycles (an event callback
  runs deep in LVGL's stack). Pressed states are cheap now (a fill colour, not a whole-card fade, which
  LVGL draws off-screen). Console `screen page <name>` switches as a tap would and logs the timing.
  PSRAM: +1.5 MB for the two buffers (2.7 MB free).
- **2026-12-15, the day series reaches Juno.** The hub's screen draws 24-hour sparklines from its own
  history; Juno's cards now draw the same ones. The hub sends `day` (its series, lows and highs:
  nothing is worked out elsewhere) after `welcome` and each time it changes, about once a minute, to the
  server and to Juno over Bluetooth (after sign-in). The server keeps the latest and gives it to each
  Juno on connect. Additive: an older hub or server just means no sparklines.
- **2026-12-16, logs and health history (observability).** Yesterday's 92-minute history gap (Starlink
  off, then a power cut before it came back) left no trace: the console isn't kept, events are only
  alerts, and the server kept only the latest health. Now the hub's important lines (Wi-Fi and server
  link with how long it was down, device visits starting and stopping to fail, holds, commands, settings,
  restarts, updates, warnings and errors) go to the console as before and to a 2,000-line PSRAM queue
  the uplink sends like events (`log`, `logsUpTo` in `welcome`; repeating failures log on change, not
  every read). The server keeps them with its own lines (hub and Juno connects, commands relayed and
  their outcome, settings) for 14 days or 50,000 lines, and a hub health sample every 5 minutes.
  `task logs -- -since 2:49pm`, `-f` to follow, `-health` for the samples.
- **2026-12-17, Workers can reach Apple's push service (checked before building push).** Apple's push
  service accepts only HTTP/2, and Cloudflare doesn't document what protocol a Worker's outgoing
  `fetch()` uses (reports conflict; local `wrangler dev` can't). Test: a fake push (invalid token) to
  Apple's sandbox. From the Mac, curl over HTTP/2 got `403 InvalidProviderToken` and over HTTP/1.1 no
  answer. From a Worker running on Cloudflare's network (`wrangler dev --remote`, a temporary preview,
  nothing deployed) it got `403 InvalidProviderToken` three times out of three: Apple understood it, so
  the server can send pushes itself. (This should have been checked when choosing Cloudflare.)

- **2026-12-18, notifications on the real phone; the old system removed.** Push works end to end (the
  test button, then each PRD case raised on demand from the console, in its real wording). Then the old
  system came out: the first hub's firmware build (the dev board, retired 2026-12-17), the phone's and
  watch's own Bluetooth to the devices and Wi-Fi to the dish (Juno reads only the hub now, closing
  `HUB-FIRST.md` phase 6), JunoKit's device decoders (their test vectors moved to the hub's tests), and
  the old alerts (the hub's rules and event queue, the server's `events` table and `/events`, the read
  state and the glance's unread count), which notifications replaced. The two-month memory test now
  runs the problem checks: flat from day 14 to day 60.
