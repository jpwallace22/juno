# Juno Hub: system design

Draft 3 · 2026-12-06 · status: **Phase 4 done (remote view + hub status in Juno); Phase 5 remote heater wired, not yet tapped from the app**

The hub is an ESP32 that lives in the van. It reads every device all the time. When you switch Starlink
on, it connects to a small cloud server so Juno can see and control the van from anywhere. Later it will
also deliver alerts as Juno push notifications.

---

## 1. Principles

1. **Starlink is off most of the time.** You switch it on only when you want remote access. The hub's
   normal state is "no internet", and everything is designed around that.
2. **Software never limits a device.** The hub and server pass commands straight through, exactly as
   Juno sends them. No run limits, preconditions, guards or rate limits. The heater has its own safeties.
3. **In the van, the phone goes direct first.** Juno reads each device over its own Bluetooth whenever
   it can. The hub only fills in devices the phone can't hear (§3.2). With the hub dead, Juno works
   exactly as today.
4. **Remote means nobody's at the van.** Only your apps exist, so while you're viewing remotely the
   hub can hold the battery and heater connections freely.
5. **Free to run.** Free Cloudflare tier. Push arrives with the paid Apple program, when that phase comes
   up. No third-party push apps.

**Non-goals:** cloud history and charts, hours of live viewing, controlling anything but the heater,
more than one user or van.

---

## 2. Facts the design rests on

| Fact | Number | Source / status |
|---|---|---|
| Hub board | ESP32-S3 (QFN56, rev v0.2), 8 MB flash, 8 MB embedded PSRAM, native USB | Read from the board |
| House battery | Redodo 12 V 280 Ah ≈ **3.58 kWh** | DEVICES.local.md |
| Starlink Mini draw | 20–40 W typical, 15 W idle | Starlink support |
| Starlink inbound | CGNAT, every inbound port blocked; the hub must dial out | Third-party, consistent everywhere |
| Starlink idle-TCP timeout | **Unknown.** Reports of long TCP connections dropping when the public IP changes on a satellite handover | Forum reports → measure |
| ESP32-S3 radio | One 2.4 GHz radio shared by Wi-Fi and BLE through time slicing; Espressif advises default power-save settings | Espressif coexistence guide |
| ESP32-S3 power | Modem sleep 10–32 mA, Wi-Fi RX ~60–90 mA, TX peaks 280–340 mA. No published figure for Wi-Fi plus continuous BLE scan | Espressif docs, vendor tables → measure |
| NimBLE | Up to 9 BLE connections | Espressif multi-connection guide |
| TLS on ESP32 | ~38–42 KB internal heap per connection | ESP-IDF mbedTLS docs |
| Cloudflare free plan | 100k Durable Object (DO) requests/day; 13,000 GB-s/day (≈ 28 h of one object awake); 100k SQLite rows written/day; 5 GB | Cloudflare DO pricing |
| Cloudflare WebSockets | Incoming messages billed 20:1; outgoing messages and protocol pings free; hibernated objects aren't billed | Cloudflare DO pricing |
| Free Apple account | No push capability; local notifications and widgets work | Apple forums |
| WidgetKit budget | ~40–70 refreshes/day for a widget you look at often | Apple WWDC21 |
| Redodo, Velit | One GATT connection at a time | Juno RESEARCH.md |
| Shelly BLU H&T | Broadcasts every 60 s | Juno |
| Toolchain | PlatformIO espressif32 6.12.0 installed (Arduino core 2.0.17); S3 toolchain present | Local |

**What this means**
- With Starlink off, **the hub has to remember** what happened, so switching Starlink on shows you the
  whole picture, not just "now".
- The hub runs 24/7, so **its own draw matters**. It should idle the Wi-Fi radio while the Starlink
  network isn't there.
- Data is close to free (§10). Power is spent on Starlink, which you control.

---

## 3. Architecture

```
 VAN                                                                     CLOUD                      YOU
┌────────────────────────────────────────────────────────────┐      ┌──────────────────────┐   ┌──────────────┐
│  Victron  ─╮                                               │      │ Cloudflare Worker     │   │ Juno (iPhone)│
│  Mopeka   ─┼─ BLE broadcasts ────╮                         │      │  /hub  (wss)          │◄─►│  remote mode │
│  Shelly   ─╯                     ▼                         │      │  /app  (wss)          │   ├──────────────┤
│                          ┌──────────────┐  wss, outbound   │      │  /snapshot (https)    │◄──│ Widget /     │
│  Redodo ── GATT ────────►│  ESP32-S3    │══════════════════════════►│                       │   │ complication │
│  Velit  ── GATT ────────►│  hub         │ only while        │      │ Durable Object "van"  │   ├──────────────┤
│                          │  7-day       │ Starlink is on    │      │  latest snapshot      │──►│ APNs push    │
│  Starlink Mini ◄─ HTTP ──│  history,    │                   │      │  history, events      │   │ (paid, later)│
│  (off most of the time)  │  rules       │                   │      │  settings             │   └──────────────┘
│                          └──────────────┘                   │      └──────────────────────┘
│  Juno in the van: unchanged, direct BLE + Starlink Wi-Fi    │
└────────────────────────────────────────────────────────────┘
```

1. **The hub dials out**, over one TLS WebSocket, whenever the Starlink network is up. Commands come
   back down the same socket.
2. **The hub is offline-first.** It keeps reading, records 7 days of history and queues events. When
   Starlink comes on, it uploads what the server missed.
3. **The server is a relay plus memory.** It holds the latest snapshot, recent history, events and
   settings. It makes no device decisions.
4. **One message format end to end.** Hub, server and app share one JSON schema (§8), and remote mode
   renders the same `VanSnapshot` as local mode.

### 3.1 Scenario A: away from the van

| Step | Time |
|---|---|
| You switch Starlink on | 0 |
| Dish online (Mini cold boot; measure) | ~2–5 min |
| Hub sees the SSID (checks once a minute), joins and connects; sends `hello`, then backfill and queued events | +0–60 s |
| Open Juno away from the van; the server sends `live:on`; the hub opens the battery and heater connections | +2–3 s |
| Cards update every 5 s; heater commands go straight through | — |
| Close Juno; after 30 s, `live:off`, and the hub drops the GATT connections | — |
| You switch Starlink off; the hub notices and turns its Wi-Fi off | — |

### 3.2 In the van: which source each card uses

Juno picks a source **per card**, not for the whole app. For each device, in order:

1. **Direct Bluetooth:** the phone has a fresh reading of its own (within that card's stale window).
2. **Hub over the van Wi-Fi:** the phone is on the Starlink Wi-Fi and the hub is reachable on the LAN
   (`junohub.local`, §5.10). No internet round trip, no Starlink data.
3. **Hub through the server:** the phone is off the van Wi-Fi but has internet (scenario A).
4. **Last known:** dimmed, with its age.

The Space Beam card keeps reading the dish directly over Wi-Fi, as today.

**Scenario B: Wi-Fi on, phone in the van, everything in Bluetooth range**

| | What happens |
|---|---|
| Battery, heater | Direct from the phone, as today |
| Solar, propane, fridge | Direct (broadcasts), as today |
| Space Beam | Direct from the dish over Wi-Fi, as today |
| Juno ↔ hub | Juno connects to `junohub.local` and says which devices it holds (`have: battery, heater`). It asks for nothing |
| Hub | Stops its background visits to the devices the phone holds, so the two don't take turns. Keeps reading broadcasts and Starlink, and keeps recording history |
| History | The hub doesn't see the battery/heater readings while Juno holds them. Juno sends its own readings for those devices to the hub every minute, so there's no gap |
| Cards | No "via hub" tag; everything looks exactly like today |

**Scenario C: Wi-Fi on, phone in the van, heater in range, battery not**

| | What happens |
|---|---|
| Heater | Direct from the phone (it hears the heater) |
| Battery | Juno has no direct reading after the stale window, so it asks the hub: `want: battery`. The hub holds the battery connection and streams it every 5 s over the LAN |
| Broadcasts | Each one direct if the phone hears it; otherwise from the hub (the hub always has them) |
| Cards | Battery shows a small **"via hub"** tag. Everything else as today |
| Heater controls | Direct, as today. If the heater were the one out of range, controls would go through the hub instead, same buttons |
| Moving around | As you walk into range, the phone's own connection takes over. Juno sends `want: none`, and the hub lets the battery go after 30 s. Walking out of range reverses it. No flapping: a source switches only after 10 s of being better |

**Scenario D: Wi-Fi off (Starlink off), phone in the van, partial range**

The hub can't be reached. Wi-Fi exists only while Starlink is on. Juno behaves exactly as today:
direct where it can hear, last known elsewhere.
Option for later: the hub also advertises a small BLE service, so Juno can reach it with no Wi-Fi. That's
worth it only if Scenario D turns out to be common.

---

## 4. Hub hardware and install

**Bought 2026-12-09; firmware work starts when the parts arrive.** Until then the hub runs on the
bare ESP32-S3 dev board (everything in §5 and the build notes was proven on it).

| Part | What | Notes |
|---|---|---|
| Hub + screen | Waveshare ESP32-S3-Touch-LCD-7 (800×480 IPS, 5-point capacitive touch, ESP32-S3N16R8) | Same chip family as the dev board: the firmware carries over; pins and the screen are new |
| CO₂ | SCD41 module (ACEIRMC), I2C 0x62, pin header | CO₂ + temperature + humidity |
| Tilt / motion | HiLetgo GY-521 (MPU-6050), I2C 0x68, pin header | Levelling and "van moved" |

**Board facts** (Waveshare wiki and mechanical drawing):
- **Power:** USB-C, 5 V only, ~450 mA with the backlight on. No 12 V input: keep the fused feed (2 A) from
  the battery bus through a quality low-draw 12 V → 5 V USB-C buck, on an always-on circuit separate
  from Starlink's.
- **Size:** glass 192.96 × 110.76 mm, ~8.5 mm deep before a case. 4× M3 brass inserts on the frame,
  126.2 mm apart horizontally. Hold it by the glass edge and the inserts, never the board.
- **Clearances:** the USB-C ports face left on the back. The orange touch ribbon wraps over the top
  edge, so a recessed or cased mount needs room above it.
- **Backlight is on/off only** (through the CH422G expander; dimming exists only on the 7B). At night:
  dark UI, screen off after ~30 s, tap to wake (touch keeps working with the backlight off).
- **Rated 0–65 °C.** The van goes below 0 when empty in winter: expect a slow or blank LCD until it
  warms; the hub keeps running. Chip temperature stays in the health data.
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
- **SCD41:** on a 10–30 cm lead out the edge of the case, opening facing the room, a few cm from the
  board's heat. Doesn't need airflow, but needs a short path to room air (no sealed pocket). Feed it the
  ambient pressure (from the heater's altitude) or it reads wrong in the mountains. Self-calibration
  assumes fresh air (~400 ppm) every few days, with the sensor powered continuously.
- **MPU-6050:** fixed solid inside the case (it must move with the van). "Set level" calibrates once,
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
- **Partitions (8 MB):** two 3 MB OTA app slots, NVS, and a small LittleFS for crash logs. Rollback if a
  new build can't boot.

### 5.2 Tasks

| Task | Core | Does |
|---|---|---|
| Wi-Fi + lwIP | 0 | System |
| NimBLE host | 1 | Espressif advises Wi-Fi and the BLE host on different cores |
| `scanner` | callbacks | Passive, continuous scan; MAC allowlist; decode Victron, Mopeka, BTHome |
| `gatt` | 1 | The only task that opens connections: battery reads, heater status/sensors, heater commands |
| `starlink` | 1 | While the dish is reachable: status, history (gRPC-Web on `192.168.100.1:9201`) |
| `net` | 1 | Watches for the Starlink SSID; Wi-Fi on/off; server WebSocket, backfill, live stream, commands |
| `local` | 1 | While on Wi-Fi: mDNS `junohub.local` + a LAN WebSocket for Juno in the van (§5.10) |
| `rules` | 1 | Runs on every state change; edge-triggered events with hysteresis |
| `console` | 1 | Serial commands for development (`state`, `heater on`, `scan`, `rssi`, `reboot`) |

All readings go into one **state store** (per device: reading, `heard_at`, RSSI, sequence number),
guarded by a mutex. Changes wake `rules` and `net`.

### 5.3 Battery and heater connections

| Mode | When | Battery / heater |
|---|---|---|
| **Background** | Always, unless live | Connect, read, disconnect every 60 s (~2 s each). This feeds history and rules |
| **Live** | A remote viewer is connected | Hold both connections and poll every 5 s, like the app. Commands go out immediately |
| **Fill-in** | Juno in the van sends `want` | Hold only the wanted devices and poll every 5 s. Leave alone the ones Juno says it `has` |

- A failed background read is retried next minute. iOS's `connect` simply waits if the hub is
  mid-visit, so the two never error on each other.
- Timeouts: connect 5 s, response 3 s.

### 5.4 Network: Starlink on or off

- **Off (normal):** Wi-Fi radio off, BLE scanning only. Once a minute, a quick Wi-Fi scan for the
  Starlink SSID (~100 ms each), so the hub doesn't hold the radio on for nothing. The interval is a
  setting; joining quickly doesn't matter.
- **SSID appears:** join, SNTP time sync, then WebSocket. Send `hello`, then backfill since the last
  upload, then queued events.
- **Connected:** heartbeat every 15 min, ping every 60 s (adjust after measuring). Live stream when told.
- **SSID gone:** close everything and go back to Off. Nothing is lost; history and events keep accumulating.

### 5.5 History and events on the hub

- One sample per minute for **7 days** in PSRAM, so a week without Starlink still uploads in full:
  - battery SOC, volts, amps;
  - solar W and yield;
  - fridge °F;
  - propane %;
  - heater state and room temp.
- Size: 7 × 1440 × 48 B ≈ 480 KB, out of 8 MB. Compressed upload is about 100–200 KB.
- **Events** queue in PSRAM (up to 2,000), timestamped when they happened.
- Fridge 24 h low/high and the other derived values are computed here, so remote matches local.
- Lost on a hub reboot, by design (no flash wear). Reboots are rare and reported.

### 5.6 Rules (alerts)

Rules come from Juno through the server and are stored in NVS. The hub evaluates them all the time,
Starlink or not. Events are informational only: **rules never act on devices.**

| Rule | Default |
|---|---|
| Heater turned on / off | Edge only |
| Heater fault (from the heater's own fault codes) | Any; CO (fault 14) marked urgent |
| Battery low | SOC < 25 % for 5 min; clears at 30 % |
| Fridge warm | > 40 °F for 30 min; clears < 38 °F |
| Propane low | < 15 % (trusted readings only); once per day |
| Device silent | No reading for 30 min |
| Hub rebooted | With the reason |

With Starlink off, events wait on the hub and arrive when it next connects, marked with when they
happened.

### 5.7 Commands

- The server forwards each command from Juno, and the hub sends the matching Velit frame (the same
  `Velit.Command` frames the app uses). **No checks or limits are added.**
- The ack reports the heater state read back afterwards, so Juno shows what actually happened.
- Only the commands Juno already has are built (heater on/off, mode, temperature, gear). The internet
  has no general-purpose BLE access.

### 5.8 Reliability

- Task watchdog on every task.
- If Wi-Fi joined but the server is unreachable for 10 min, restart Wi-Fi.
- **Health** (sent in `hello` and heartbeats): reset reason, uptime, minimum free internal heap, chip °C,
  Wi-Fi RSSI, BLE RSSI per device, firmware version.
- Brownouts (e.g. heater glow plug and Starlink starting together) show up as a reset reason.

### 5.9 Config and secrets

- `firmware/include/secrets.h` (gitignored): Starlink SSID and password, Victron key, device MACs, hub
  token, server host.
- NVS (from Juno): rules, propane full mark, intervals.
- The ESP32 sees real MAC addresses, so propane needs no SYNC claiming. The full mark comes from Juno.

### 5.10 Local link (Juno in the van)

- While on the Starlink Wi-Fi, the hub announces `junohub.local` (mDNS, `_junohub._tcp`) and serves a
  WebSocket on the LAN. It uses the same messages as the server (§8) plus `have` and `want`, and
  requires the same app token.
- Juno → hub: `{"t":"hello","have":["battery","heater"],"want":[]}`, re-sent whenever either list
  changes, plus `{"t":"reading","dev":"battery",…}` once a minute for devices it holds (history).
- Hub → Juno: `snap` every 5 s for the wanted devices and the broadcasts, plus `ack` for commands.
- The Starlink router's LAN is the van's own network, with nothing exposed to the internet.
- Juno needs `NSBonjourServices` (`_junohub._tcp`) in Info.plist. The local-network permission already exists.

### 5.11 Updates

1. USB at the desk (`pio run -t upload`).
2. ArduinoOTA on the van Wi-Fi (password protected).
3. Later, maybe: pull a signed build from the server while Starlink is on.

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

| Route | Auth | Use |
|---|---|---|
| `GET /hub` → WebSocket | hub token | The hub's socket |
| `GET /app` → WebSocket | app token | Juno's remote mode |
| `GET /snapshot` | app token | Latest snapshot and its age (widgets, complication) |
| `GET /history?since=` | app token | Per-minute history uploaded by the hub |
| `GET /events?since=` | app token | Alerts list |
| `PUT /settings` | app token | Rules, propane full mark → stored, then sent to the hub on its next connect |

### 7.2 Durable Object `van`

- **SQLite:**
  - `latest(json)`.
  - `history(ts, json)`, kept 30 days.
  - `events(ts, rule, level, json)`, kept 90 days.
  - `settings(json, version)`.
- **Sockets** use the hibernation API; hub pings are free protocol pings.
- **Live switch:** first app socket opens → `live:on` to the hub. Last one closes → wait 30 s, then
  `live:off`.
- **Commands:** relayed to the hub with an id. If the hub isn't connected (Starlink off), Juno is told
  right away: "Van offline, last seen 3 h ago". Nothing queues, so a command never fires hours later.
- **Last seen:** stored on every hub message and shown in Juno. No "offline" alerts, because offline is normal.
- **Push** (paid phase): sends each new event to APNs.

### 7.3 Quota check (free plan)

| Item | Typical day with Starlink on 2 h | Free limit |
|---|---|---|
| DO requests | Backfill + 8 beats + 1 h live (~36) + app HTTP (~100) ≈ 200 | 100,000 |
| Rows written | History backfill ~1,440 + events + beats ≈ 1,600 | 100,000 |
| Duration | Hibernated except while messages arrive | 13,000 GB-s |

Backfill is written as 1 row per hour of samples (24 rows/day), not 1 per minute, so even a week's
upload is ~170 rows.

---

## 8. Messages

JSON. `at` is Unix seconds from the hub's clock (SNTP when online; otherwise the last synced time plus
uptime). The server adds `rx` on receipt.

```jsonc
// hub → server
{"t":"hello","fw":"0.3.0","reset":"brownout","up":86400,"cfg":7,"h":{HEALTH}}
{"t":"hist","from":…,"step":60,"b":"<base64 packed samples>"}          // backfill, in chunks
{"t":"event","id":"e91","rule":"heater-on","lvl":"info","at":…,"v":{…}}
{"t":"beat","at":…,"s":{SNAPSHOT},"h":{HEALTH}}                         // every 15 min while online
{"t":"snap","at":…,"s":{SNAPSHOT}}                                       // every 5 s, live only
{"t":"ack","id":"c42","ok":true,"heater":{…state read back…}}
{"t":"ack","id":"c43","ok":false,"why":"heater-not-responding"}         // BLE failure, not a policy

// server → hub
{"t":"live","on":true}
{"t":"cmd","id":"c42","heater":{"on":true,"thermostat":true}}
{"t":"settings","v":8,"rules":[…],"propaneFullMM":250}

// SNAPSHOT: one object per card, each with "age" in seconds (null = never heard)
{"battery":{"soc":82,"v":13.31,"a":-4.2,"tC":14,"age":3},
 "solar":{"w":212,"state":"bulk","yieldWh":640,"age":1},
 "heater":{"state":1,"on":true,"thermo":true,"set":68,"room":61,"fault":0,"age":4},
 "propane":{"pct":41,"q":3,"age":8},
 "fridge":{"f":36.5,"rh":62,"lo":34.1,"hi":39.8,"age":41},
 "starlink":{"state":"online","ms":46,"up":0.997,"w":21,"age":5}}
```

The app decodes this as `VanSnapshot` in JunoKit. Fixtures are shared with the firmware's native tests.

---

## 9. Juno (iPhone, watch, widgets)

### 9.1 Where data comes from

Per card, in this order (scenarios in §3):

| Source | When |
|---|---|
| Direct BLE | The phone has a fresh reading of its own |
| Hub over the LAN | On the van Wi-Fi and `junohub.local` answers → card tagged "via hub" |
| Hub through the server | Off the van Wi-Fi, internet available → card tagged "Remote" |
| Last known | Nothing else; "Van offline · last seen …" when the server has nothing fresher |

A source switches only after it has been better for 10 s, so cards don't flap at the edge of range.

- iOS closes sockets in the background, so live remote works only with Juno open.
- **Cards:** the same cards, with a small "Remote" tag and each reading's age. Heater controls send
  `cmd` and show pending until the ack.
- **After Starlink comes on,** Juno can show what happened while it was off: the event list, plus the
  fridge low/high and battery history from the backfill.

### 9.2 Glance without opening

- A Home Screen widget and the watch complication fetch `/snapshot` on WidgetKit's schedule
  (~every 20–30 min). They show battery %, heater on/off and the reading's age.
- They don't need the paid program. With it, they can refresh on change by push.

### 9.3 Settings (new)

- Alert rules: on/off and thresholds.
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

Juno's own APNs push only, which needs the paid Apple Developer Program. You'll join it when Phase 9
comes up.

| Stage | What works |
|---|---|
| **Before the upgrade** | The hub evaluates rules and the server stores every event. Juno shows an **Alerts list** and a badge on the affected card. Widgets and the complication show the latest alert |
| **After the upgrade** | The server also sends each event to APNs: alerts from Juno, **time-sensitive** for urgent ones (CO, heater fault), an action button on the notification (e.g. "Turn heater off"), and a heater **Live Activity** |

- **Starlink off means no push either way.** Events wait on the hub and arrive when it next connects,
  marked with when they happened.
- The rules engine emits `{rule, level, text, deepLink}`. Only the server's "send" step changes at the
  upgrade.
- The paid program also brings 1-year signing instead of 7 days.
- Critical Alerts (bypass silent mode) need Apple's special entitlement, so they're out of scope.

---

## 12. Failure modes

| What breaks | What happens | What you see |
|---|---|---|
| Starlink off (normal) | Hub reads, records and queues | "Van offline · last seen …" |
| Starlink drops briefly (handover) | Socket reconnects (1, 2, 4… 60 s), then backfills the gap | Nothing, or seconds of staleness |
| Hub crashes | Watchdog reboot; the reason in the next `hello` | "Hub rebooted: watchdog" event; that history is lost |
| Hub dead | Nothing uploads | "Last seen" stays old, even with Starlink on. Hub status shows it |
| Command while offline | Server answers immediately | "Van offline" |
| BLE read fails | Retried next minute | That card's age grows |
| Cloudflare down | Hub retries; history and events keep accumulating | Remote unavailable |
| Bad firmware | Boot rollback | "Hub rebooted: rollback" |
| Clock not synced | Times run from the last sync plus uptime; the server notes the receive time | — |

---

## 13. Security

- **TLS everywhere.** The hub validates the server certificate (`esp_crt_bundle`).
- **Two tokens** (hub and app), 256-bit random, stored as Worker secrets and in the gitignored secrets
  files. Rotate one to revoke it.
- **No inbound ports.** ArduinoOTA listens on the van LAN only, with a password.
- Alert text carries no location.

---

## 14. Repo layout

```
juno/
  firmware/                 PlatformIO project (hub)
    src/  include/  test/   native tests reuse the shared vectors
    include/secrets.h       gitignored
  server/                   Cloudflare Worker + DO (TypeScript, wrangler)
  JunoKit/
    Sources/JunoKit/VanSnapshot.swift
    Tests/…/Fixtures/vectors.json   device frames → expected values (Swift + C++)
  docs/HUB.md
```

---

## 15. Phases

Each phase has a test that says it's done. I build and verify; you deploy.

| # | Phase | Done when |
|---|---|---|
| 0 | **Measure.** Hub draw with a USB power meter (Wi-Fi off/on); RSSI per device from the mount spot; whether the Mini's SSID works for the ESP32 (2.4 GHz) | Real numbers in this doc |
| 1 | **Scanner.** Wipe, flash; Victron, Mopeka and Shelly on serial; native decoder tests from shared vectors | Serial matches Juno's cards |
| 2 | **GATT.** Battery and heater background reads; heater commands from the console | Hub and phone both read all day with no errors on either |
| 3 | **Offline-first.** State store, 7-day history, event queue, rules; SSID watch, Wi-Fi on/off; Starlink reads | `state` dump matches Juno; a day of history recorded with Starlink off |
| 4 | **Server + remote view.** Worker/DO, hub socket, backfill, live mode; Juno remote mode (read-only), last seen | Starlink switched on → Juno over cellular shows the van and the backfilled day |
| 5 | **Remote heater.** `cmd`/`ack` | Heater on and off from cellular |
| 5b | **In-van fill-in.** mDNS + LAN socket on the hub; per-card source in Juno; `have`/`want` | Scenario C: walk out of battery range with the heater still in range, and the battery card switches to "via hub" and back |
| 6 | **Alerts in Juno.** Rules from settings, events list, card badges | Each default rule shows up after a controlled test |
| 7 | **Glance.** Widget + complication from `/snapshot` | The watch face shows the van away from it |
| 8 | **Hardening + OTA.** Watchdogs, rollback, ArduinoOTA, the measured ping interval | A week unattended, with Starlink cycled several times |
| 9 | **Push (paid Apple program).** APNs, time-sensitive level, action button, heater Live Activity | An alert arrives with Juno closed |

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
- The module's temperature rating versus the van's summer interior.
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
  or by the router's address) and serves its console on `junohub.local:23` (`nc junohub.local 23`). This is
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
  and are what the hub runs. `pio test -e native` runs them on a simulated clock (`test/test_core`):
  30 days of history (exactly the last 7 days kept, one row a minute, no gaps); 10,000 alerts (newest
  2,000 kept); each rule's timing and hysteresis; Starlink off for a week then on (one scan a minute,
  rejoined within a minute); a join that keeps failing; 100,000 strangers' devices (list stays at five);
  and 60 days of everything together, with a counting allocator: memory in use identical on day 2 and
  day 60 (500,752 bytes, 7 blocks). It found one real bug: 32-bit `millis()` wraps after 49.7 days, which
  would have corrupted history and alert times; all time is now 64-bit (`esp_timer`). Not covered by the
  simulation: memory inside the BLE and Wi-Fi libraries themselves. The report's "lowest" heap figure
  (and later the heartbeat) watches that on the real hub.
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
  `websocat`: state on connect, a snapshot every 5 s while watching, `{"temp":67}` acked in 3 s (the hub
  now skips waiting when the heater already shows what was asked). The heater was never turned on.
- **2026-12-06, ready to install (no more USB):**
  - Updates over Wi-Fi: `pio run -e hub-ota -t upload` (password in gitignored `ota.ini` and `secrets.h`).
    Tested: ~100 s, restarted, confirmed itself.
  - Rollback: Arduino's automatic "mark good at boot" is overridden; a new build is confirmed only when it
    reaches the server. On Wi-Fi for 10 min without reaching it → marked bad and restarted onto the
    previous build. If Starlink goes off before it's confirmed, it keeps running, and the next restart
    returns to the last confirmed build. Tested with a deliberately broken build
    (`PLATFORMIO_BUILD_FLAGS="-DHUB_TEST_BAD_SERVER -DHUB_PROVE_WITHIN_MIN=2"`): rolled back on its own.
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
  - Simulator: `-demoEmpty -liveHub` = Juno away from the van against the real server.
- **2026-12-06, alerts in Juno:** the Hub pill shows unread alerts (yellow, red if any are urgent); the Hub
  sheet lists the last 30, newest first; opening it marks them read. Juno fetches new ones in its
  once-a-minute check (`/events?since=`) and takes live ones in remote mode. Juno records when the phone
  itself held the battery/heater (`LocalPresence`) and hides "Battery/Heater silent" alerts from those
  times (plus their "back"), the false alarm noted above; the proper hub-side fix comes with push.
  Unplanned restarts (crash, watchdog, brownout) are now warnings, not info.
