# Juno: device protocol research

Started 2026-11-29 (feasibility for a sideloaded iPhone app). Updated 2026-12-09 with every device Juno
now reads, and with what was confirmed on the real hardware.

**Verdict: feasible, and built.** Every device is readable over CoreBluetooth (and by the ESP32 hub) with
no MFi or private APIs. Confidence at the start was Victron high, Redodo medium-high, Velit medium (one
hobbyist source); all three were then confirmed on the van with the Mac probe (`scripts/`).

---

## Overview

```mermaid
flowchart LR
  subgraph Passive["Broadcasts: listen only, never connect"]
    VIC["Victron SmartSolar<br/>manufacturer data 0x02E1<br/>AES-128-CTR"]
    MOP["Mopeka propane<br/>manufacturer data 0x0059"]
    SHE["Shelly BLU H&T<br/>BTHome v2, service FCD2"]
  end
  subgraph GATT["Connect and poll: one connection at a time"]
    RED["Redodo battery<br/>FFE0 / FFE1 / FFE2"]
    VEL["Velit heater<br/>FFE0 / FFE1 / FFE2"]
  end
  subgraph LAN["Local network"]
    DISH["Starlink Mini<br/>gRPC-Web over HTTP"]
  end
  Passive --> R[Reader: Juno or the hub]
  GATT <--> R
  DISH --> R
```

| Device | Transport | Source | Status |
|---|---|---|---|
| Victron SmartSolar MPPT 100/30 | Encrypted broadcast | Official Victron protocol | Confirmed 2026-11-29 |
| Redodo 12 V 280 Ah LiFePO4 | GATT poll | Community reverse engineering | Confirmed 2026-11-29 |
| Velit gasoline heater | GATT poll + commands | One hobbyist source | Confirmed 2026-11-29 (read), 2026-12-06 (commands) |
| Mopeka propane sensor | Broadcast | ESPHome's format | In use since 2026-11 |
| Shelly BLU H&T (fridge) | BTHome v2 broadcast | Open BTHome spec | In use since 2026-11 |
| Starlink Mini | gRPC-Web on the dish's LAN | Unofficial; fields read from the dish by reflection | In use since 2026-11 |

## iOS and platform constraints

- **CoreBluetooth only.** Needs `NSBluetoothAlwaysUsageDescription` in Info.plist.
- **No MAC addresses on iOS.** A peripheral's identifier is a per-phone UUID. Identify devices by
  advertised name, service UUID or manufacturer data; remember the identifier after first discovery.
  (The ESP32 sees real addresses, so the hub uses an address allowlist.)
- **Redodo and Velit both use service `FFE0`** (notify `FFE1`, write `FFE2`), a generic HM-10-style
  module. They're told apart by advertised name, not service.
- **One connection at a time per device.** While the Redodo or Velit app is connected, nothing else can
  connect, and the other way round.
- **Foreground is the realistic mode on iOS.** Background scanning drops duplicate advertisements, which
  breaks Victron's continuous readout.
- **Sideloading:** a free Apple ID signs for 7 days; the paid program for a year.
- **Crypto:** CryptoKit has no AES-CTR, so the keystream is built from AES-128-ECB with CommonCrypto
  (mbedTLS AES on the hub).

---

## 1. Victron SmartSolar MPPT: Instant Readout (passive)

Official protocol, widely implemented (keshavdv/victron-ble, ESPHome, SignalK). Scan only, never connect.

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

**The key:** VictronConnect → device → ⚙ → ⋮ → Product Info → enable "Instant Readout via Bluetooth" →
"Instant Readout Details" → Show. It stays fixed unless the controller's Bluetooth settings are reset.
Kept in the gitignored secrets files, never in the repo.

**Confirmed 2026-11-29:** the key decrypts; record type `0x01`. Sample: absorption, 14.19–14.22 V,
+2.3–2.6 A, PV 36–37 W, 500 Wh today. A new broadcast every ~1–3 s.

## 2. Redodo LiFePO4 battery: GATT poll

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

On iOS the response can arrive split across notifications depending on MTU: buffer until the length
matches. On the Mac it arrived as one notification.

## 3. Velit gasoline heater: GATT poll and commands

Single source: dwestcott/velit-ble (ESPHome, tested on firmware 3.80 only). Advertised names `VELIT`,
`VLIT`, `D30` (this one `VELIT-VB52_FHJ/4/1`). No pairing.

```mermaid
sequenceDiagram
  participant R as Reader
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

## 4. Mopeka propane sensor (passive)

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
- **Percent** needs the tank's full mark (mm), set in Juno. iOS has no addresses, so Juno claims the
  sensor by its ID (press SYNC); the hub matches its address.

## 5. Shelly BLU H&T in the fridge: BTHome v2 (passive)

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

## 6. Starlink Mini: local gRPC-Web

Unofficial. The dish answers on its own LAN address (the standard Starlink dish address, port 9201) with
gRPC-Web over plain HTTP. It's local only, so reading it uses no Starlink data. Field numbers were read
from the dish itself by gRPC reflection and decoded by hand (no protobuf library).

```mermaid
sequenceDiagram
  participant R as Reader (Juno or hub)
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

Juno's `NSAllowsLocalNetworking` allows the plain HTTP; the local-network permission covers the rest.

---

## Tools

- **The Mac probe** (`scripts/`, see its README) checked the Victron, Redodo and Velit protocols on the
  van before any app code.
- **nRF Connect** (free iOS app) shows names, services and raw bytes.
- **Shared vectors:** real captures (IDs zeroed) in `JunoKit/Tests/JunoKitTests/Fixtures/vectors.json`
  are decoded by both the Swift and the C++ tests.

## Sources

- https://github.com/keshavdv/victron-ble
- https://communityarchive.victronenergy.com/questions/187303/victron-bluetooth-advertising-protocol.html
- https://github.com/patman15/aiobmsble (aiobmsble/bms/redodo_bms.py)
- https://github.com/patman15/BMS_BLE-HA
- https://github.com/csabaala/esphome-redodo-bms
- https://community.home-assistant.io/t/esphome-redodo-jbd-bms-ble-monitor-for-12v-24v-batteries/989581
- https://github.com/dwestcott/velit-ble (PROTOCOL.md)
- https://bthome.io/format/
- ESPHome `mopeka_pro_check` component
