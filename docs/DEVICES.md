# Device protocols

How each device in the van talks, byte by byte, with what was confirmed on the real hardware. The hub's decoders are
`firmware/lib/juno`, tested against real captures in `firmware/test/fixtures/vectors.json`. How often the hub reads each one is in
[`HUB.md`](HUB.md#what-it-reads).

| Device | Transport | Source | Confirmed on the van |
|---|---|---|---|
| Victron SmartSolar MPPT 100/30 | Encrypted Bluetooth broadcast | Victron's own protocol | Yes |
| Redodo 12 V 280 Ah battery | Bluetooth connection, polled | Community reverse engineering | Yes, fields marked ✓ |
| Velit gasoline heater | Bluetooth connection, polled, commands | One hobbyist's source | Yes, items marked ✓ |
| Mopeka propane sensor | Bluetooth broadcast | ESPHome's format | In use |
| Shelly BLU H&T (fridge) | Bluetooth broadcast, BTHome v2 | Open BTHome spec | In use |
| Starlink Mini | gRPC-Web on the van's Wi-Fi | Unofficial, read from the dish itself | In use |
| MaxxFan 7500K, through a VanTurtle board | Bluetooth, our own firmware | The manual, and measurements | Yes |
| 2023 Ram ProMaster: locks and engine | Ram's cloud, then the van's modem | Unofficial, py-uconnect | Lock and unlock. Remote start not yet |

- **The battery and heater take one connection at a time.** While the maker's app is connected nothing else can be, and the other
  way round. Both use service `FFE0` (notify `FFE1`, write `FFE2`), a generic module, so tell them apart by address or name.
- **Only the hub connects to them,** the van's locks and engine apart: those are the server's. The Mac probe (`scripts/README.md`) can too, for protocol work.

## Victron solar charger

Victron calls it Instant Readout. Scan only, never connect.

```mermaid
flowchart LR
  A[Advertisement] --> B{Company ID 0x02E1<br/>record 0x10?}
  B -->|no| X[ignore]
  B -->|yes| C{Key's first byte<br/>matches byte 7?}
  C -->|no| X2[wrong key]
  C -->|yes| D["Counter block = IV (2 bytes LE) + 14 zero bytes"]
  D --> E[AES-128-ECB of each counter block = keystream]
  E --> F[XOR with the ciphertext]
  F --> G[Bit-packed solar record]
```

**Advertisement payload** (after the company ID, little-endian):

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Prefix (`0x10` = product advertisement) |
| 2 | 2 | Model ID (MPPTs ≈ `0xA040–0xA07E`; this one `0xA056`, SmartSolar 100/30) |
| 4 | 1 | Readout type (`0x01` = solar charger) |
| 5 | 2 | IV / counter (LE) |
| 7 | 1 | First byte of the key (quick wrong-key check) |
| 8 | N | AES-128-CTR ciphertext |

The counter increments as a little-endian 128-bit integer.

**Decrypted solar record** (bit-packed, LSB first):

| Bits | Field | Scale | Not available |
|---|---|---|---|
| 0–7 | Charge state (0 off, 2 fault, 3 bulk, 4 absorption, 5 float, …) | — | 0xFF |
| 8–15 | Charger error (0 = none) | — | 0xFF |
| 16–31 | Battery voltage (signed) | ÷100 V | 0x7FFF |
| 32–47 | Battery current (signed) | ÷10 A | 0x7FFF |
| 48–63 | Yield today | ×10 Wh | 0xFFFF |
| 64–79 | PV power | 1 W | 0xFFFF |
| 80–88 | Load current (9 bits) | ÷10 A | 0x1FF |

**Yield today isn't midnight to midnight:** the charger starts it again about 4.5 h after the last sun (21:11 to 21:15 every night
from 2026-12-22 to 28). The hub adds up its own total from how much it rises (`SolarDay`).

**The key:** VictronConnect → device → ⚙ → ⋮ → Product Info → enable "Instant Readout via Bluetooth" →
"Instant Readout Details" → Show. It stays fixed unless the controller's Bluetooth settings are reset.
Kept in the gitignored secrets files, never in the repo.

## Redodo battery

Reverse-engineered by the community (aiobmsble / BMS_BLE-HA, csabaala/esphome-redodo-bms); LiTime-family
BMS. Advertised names like `R-12…`, `RO-12…`, `P-12…`, `L-12…` (this one `R-12280BNN200`); manufacturer
ID `0x585A` also seen.

| Item | Value |
|---|---|
| Service / notify / write | `FFE0` / `FFE1` / `FFE2` (write without response) |
| Poll command | `00 00 04 01 13 55 AA 17` |
| Response | ≥ 104 bytes (105 seen), little-endian. Bytes 0–1 = `00 00`; total length = byte 2 + 4; last byte = 8-bit sum of the rest |
| Pairing | None. A Bluetooth password set in the maker's app would block third-party connections (none set) |

**Response fields** (✓ = confirmed against the maker's app):

| Offset | Type | Field |
|---|---|---|
| 12 | u16 | Pack voltage ÷1000 V ✓ (matches the cell sum; the u32 at 8 is something else) |
| 16–46 | 16 × u16 | Cell mV, 0 = unused slot ✓ (4 cells) |
| 48 | i32 | Current ÷1000 A, + = charging |
| 52, 54 | i16 | Cell temp, MOSFET temp, °C ✓ |
| 62 | u16 | Remaining Ah ÷100 ✓ |
| 64 | u32 | Capacity Ah ÷100 ✓ |
| 68 | u32 | Not a simple heater flag (`48 00 01 00` seen) |
| 76 | 8 bytes | Protection / fault flags |
| 90 | u16 | SOC % ✓ |
| 92 | u32 | Health % ✓ |
| 96 | u32 | Cycles ✓ |

A reply can arrive split across notifications: buffer until the length matches.

## Velit heater

Single source: dwestcott/velit-ble (ESPHome, tested on firmware 3.80 only). Advertised names `VELIT`,
`VLIT`, `D30` (this one `VELIT-VB52_FHJ/4/1`). No pairing.

```mermaid
sequenceDiagram
  participant R as Hub
  participant H as Heater
  R->>H: connect, subscribe FFE1
  R->>H: status query (function 0x0A)
  H-->>R: status
  R->>H: sensor query (function 0x0B)
  H-->>R: sensors
  opt command
    R->>H: command frame (0x01, 0x02, 0x00, 0x08 or 0x07)
    Note over H: keeps reporting the old state for ~3 s
    loop once a second, up to 8 s
      R->>H: status query
      H-->>R: status
    end
  end
  R->>H: disconnect
```

**Frames** (big-endian; checksum = sum of all preceding bytes & 0xFFFF):

| Part | Command (reader → heater) | Response (heater → reader) ✓ |
|---|---|---|
| Start | `55` | `AA` |
| Length | 1 byte | 1 byte = total length − 2 |
| Master address | `00 00 00 01` | `00 00 00 01` |
| Slave address | `00 00 00 2D` | `00 00 00 2D` |
| Marker | — | `53 46` |
| Function | 1 byte | 1 byte |
| Data | per function | per function |
| Checksum | 2 bytes | 2 bytes |

Writes with response work; one notification per reply.

**Functions**

| Function | Data sent | Reply / effect |
|---|---|---|
| `0x0A` status | `00` | 7 bytes: fault, mode (1 manual / 2 thermostat), gear 1–5, set temp (heater's unit), state (0 standby, 1 running, 2 cooling, 3 overtemp standby, 4/5 cleaning), byte 5 (power W per the source; questionable in standby), pump Hz × 10 |
| `0x0B` sensors | `00` | 13 bytes, u16 each: fault, supply voltage ÷10, fan RPM (unreliable), inlet temp, casing temp, outlet temp, altitude (**signed**, metres: below sea level comes as e.g. `0xFFCF` = −49). `0xFFFF` = n/a |
| `0x01` start | 1 manual / 2 thermostat | Starts the heater ✓ |
| `0x02` shutdown | — | Stops it ✓ |
| `0x00` set mode | mode | Manual ↔ thermostat ✓ |
| `0x08` set temperature | 4–37 °C or 40–99 °F | ✓ |
| `0x07` fan gear | 1–5 | Manual mode |

- **Temperatures:** °C mode raw − 50, °F mode raw − 60 ✓ (inlet 86 °F matched a thermometer). The unit
  follows the set temp: 4–37 → °C, 40–99 → °F ✓ (2026-12-24: set to 54, the room read 57 °F as °F; sent 29, it
  answered 84, so a Celsius number is converted).
- **Altitude:** correct on the second read ✓; the first read after a connect can be garbage (4779 seen),
  so it's discarded.
- **Supply voltage** reads ~1.3 V under the battery (wire drop or heater calibration).
- **Firmware query:** version bytes `FFFF`; payload bytes 4–7 `03 01 01 07` may be the version.
- **Fault codes 1–15:** ignition fail, flame out, voltage, heat-exchanger temp, ignition sensor, outlet
  sensor, fuel pump, fan, inlet sensor, glow plug, ambient temp, altitude, fan blockage, CO (14), LIN
  communication.

## Mopeka propane sensor

Mopeka Pro Check family, bottom-up LPG; ESPHome's format. Manufacturer data, company ID `0x0059`, 10
bytes after the ID.

| Byte | Field |
|---|---|
| 0 | Sensor type: `0x03` Pro Check, `0x06` Lippert, `0x08` Pro+, `0x0C` Universal (others ignored) |
| 1 | Battery: low 7 bits ÷ 32 V |
| 2 | Bit 7 = SYNC button pressed; low 7 bits = temperature + 40 °C |
| 3–4 | Low 14 bits (LE) = raw level; top 2 bits of byte 4 = read quality 0–3 |
| 5–7 | Sensor ID (last 3 address bytes) |
| 8, 9 | Tilt X, Y (signed, ÷1024 g) |

- **Level (mm)** = raw × (0.573045 − 0.002822 × T − 0.00000535 × T²), with T the raw temperature byte.
- **Trusted** only at quality ≥ 2; lower-quality levels are ignored, and the last trusted one is kept
  with its age.
- **Percent** needs the tank's full mark, which is one of the hub's settings ([`MESSAGES.md`](MESSAGES.md#settings)).

## Shelly fridge sensor

Open spec (bthome.io). Service data under UUID `FCD2`. Unencrypted (an encrypted flag in the first byte
is rejected). A broadcast every 60 s, per Shelly.

| Object ID | Field | Scale |
|---|---|---|
| `0x00` | Packet ID | — |
| `0x01` | Battery | % |
| `0x02` | Temperature | signed, × 0.01 °C |
| `0x03` | Humidity | × 0.01 % |
| `0x2E` | Humidity | 1 % |
| `0x45` | Temperature | signed, × 0.1 °C |
| `0x57` | Temperature | signed, 1 °C |
| `0x3A` | Button | pressed / not |

Other objects are skipped by their known sizes, so unknown sensors don't break the parse.

## Starlink Mini

Unofficial. The dish answers on its own LAN address (the standard Starlink dish address, port 9201) with
gRPC-Web over plain HTTP. It's local only, so reading it uses no Starlink data. Field numbers were read
from the dish itself by gRPC reflection and decoded by hand (no protobuf library).

```mermaid
sequenceDiagram
  participant R as Hub
  participant D as Dish
  R->>D: POST Device/Handle, get_status (request field 1004)
  D-->>R: status: uptime, latency, drop rate, downlink, obstruction, alerts, disablement
  R->>D: POST Device/Handle, get_history (request field 1007)
  D-->>R: last ~15 min, one sample a second: latency, drop rate, power, outages
  R->>R: summary: state, latency, up fraction, power now/avg/min/max, dropouts by cause, top alert
```

| Item | Value |
|---|---|
| Framing | gRPC-Web: 1 flag byte + 4-byte length, then the protobuf message |
| Requests | `get_status` (field 1004) and `get_history` (field 1007), each an empty message |
| Summary states | online, obstructed, no signal, offline, account issue |
| Outage causes | starting up, stowed, overheated, no schedule, no satellites, obstructed, no downlink, network, moving, cable test, sleeping, searching sky, RF off |
| Alerts | motors stuck, too hot (shut down or slowed), unexpected location, not level, slow Ethernet, update pending, melting snow, power supply too hot, power-save sleep, low motor current, weaker signal, obstruction map reset, water in dish or router, no Ethernet link |

### Starlink's account service

Unofficial: what starlink.com's own pages use. Starlink's documented API needs an Enterprise account. Each answer is JSON.

| Step | Request | Sent with it |
|---|---|---|
| 1. Access for 15 min | `www.starlink.com/api/auth/auth/refresh-token` | The sign-in: the `Starlink.Com.Access.V1` cookie with its parts `C1`, `C2` (about 5.5 KB). `Starlink.Com.Sso` alone is refused |
| 2. The account and line, once | `api.starlink.com/webagg/v2/accounts/service-lines` | `Authorization: Bearer` with the access, and no cookie: both together are refused |
| 3. The usage | `api.starlink.com/telemetryagg/v1/data-usage/account/…/service-line/…/annotated` | The same |

The usage has seven billing months. Each has `dailyData`: a day's GB per kind of data, in the order of `dataBuckets` ("Low Speed Data",
"Roam Data"). Months and days start at midnight UTC. The plan's limit is `servicePlan.usageLimitGB`.

## MaxxFan and its board

The fan has no radio of its own. A VanTurtle Smart Controller plugs into its wall-panel port over an 8-wire Ethernet cable,
presses its buttons and measures its power. What the hub does with that is in [`HUB.md`](HUB.md#roof-fan); the messages
between them are in `firmware/lib/fanlink/src/fanlink.h`.

| The board | |
|---|---|
| Chip | ESP32-C3, 4 MB flash |
| Power sensor | INA226 at I2C 0x44, SDA = GPIO18, SCL = GPIO19. Its resistor isn't published: 10 mΩ is assumed, so watts are approximate |
| Auto light | GPIO7, low when the fan is in Auto |
| Lights | GPIO2 red, GPIO8 green, lit when low. Both must be high as the chip starts |
| Flashing | Over the serial header with a **3.3 V** adapter at 115200 baud, holding CALIBRATE while powering up. After that, over Wi-Fi |

| The fan | Measured |
|---|---|
| Stopped | 0.3 W |
| Speeds 1 to 10 | 2, 3.6, 6.3, 11, 16, 19, 23, 31, 40, 50 W |
| Lid | About 7 s each way, ending with a peak of 6 to 19 W |
| Reversing the air | Stops for about 5 s |
| Slowing down | Coasts for about 4 s, so a reading taken sooner misleads |
| A press | Held 150 ms, then 100 ms before the next. On/Off needs 750 ms, holding Auto 3.5 s |
| Holding Auto | Sets its thermostat to exactly 78 °F |
| After losing power | Stopped, lid where it was, thermostat at 78 °F |

It beeps at every press, and speed and temperature move one step a press.

## The van's locks and engine

Through Ram's connected services, which have no public interface. `server/src/ram.ts` follows py-uconnect 1.0.6 (brand `RAM_US`).

1. **Sign in,** five requests: three to the login page (Gigya), one that swaps its token for an AWS identity, one for AWS keys. They last 60 min.
2. **The vehicle,** for its VIN and platform.
3. **The PIN,** in base64, for a token that commands need. `expiry` is how long it lasts, in milliseconds.
4. **The command,** a `POST` to `remote/`: `RDL` locks, `RDU` unlocks, `REON` and `REOFF` start and stop the engine. The answer has a `correlationId`.
5. **How it went,** from `remote/<correlationId>/status/`: `responseStatus` is `pending`, then `success`.

From 2 on, requests are signed with AWS signature version 4. Measured on the van:

| What | Found |
|---|---|
| Sign-in | 2.0 to 2.8 s. Works from Cloudflare |
| The PIN, the command | 0.4 to 0.8 s, 0.5 s |
| Done, after Ram took it | 7 to 10 s |
| Remote start, not on the account | 403 to the command, at once |
| Whether it's locked, doors, engine | **Not reported for this van:** `remote/status/` is empty. `last-status/` is too |
| Fuel, tires, battery, mileage | In `status/`, from the last drive. Commands don't refresh it. Not used |

**Remote start,** from the 2023 ProMaster owner's manual (p. 18): it runs 15 min, twice at most, then the ignition has to be switched on in person.
It won't start unless the van is in Park with the ignition off, the doors, rear doors and hood closed, the hazards off, the brake not pressed, enough battery and
fuel, the alarm not going off and no check-engine light. Starting with the fob locks the doors; whether Ram's cloud does too isn't known.

Not seen yet: what Ram answers when the van refuses, how many wrong tries lock the account, and a remote start that works.

## Sources

- https://pypi.org/project/py-uconnect/
- https://github.com/keshavdv/victron-ble
- https://communityarchive.victronenergy.com/questions/187303/victron-bluetooth-advertising-protocol.html
- https://github.com/patman15/aiobmsble (aiobmsble/bms/redodo_bms.py)
- https://github.com/patman15/BMS_BLE-HA
- https://github.com/csabaala/esphome-redodo-bms
- https://community.home-assistant.io/t/esphome-redodo-jbd-bms-ble-monitor-for-12v-24v-batteries/989581
- https://github.com/dwestcott/velit-ble (PROTOCOL.md)
- https://bthome.io/format/
- ESPHome `mopeka_pro_check` component
- https://vanturtle.com/vtsc-docs/custom-firmware-specification/
