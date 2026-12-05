# Juno — BLE Feasibility Research (2026-11-29)

Goal: single-screen personal iPhone app (sideloaded, not App Store) showing
1. Redodo LiFePO4 battery, 2. Victron SmartSolar MPPT, 3. Velit diesel heater (read now, control later).

**Verdict: feasible.** All three are readable via CoreBluetooth with no MFi/private APIs.
Confidence: Victron high · Redodo medium-high · Velit medium (one hobbyist source).

---

## iOS / platform constraints

- **CoreBluetooth only.** Need `NSBluetoothAlwaysUsageDescription` in Info.plist.
- **No MAC addresses on iOS.** `CBPeripheral.identifier` is a per-phone UUID. Identify devices by
  advertised name, service UUID, or manufacturer data; persist the identifier after first discovery.
- **Redodo and Velit both use service `FFE0`** (notify `FFE1`, write `FFE2`) — a generic HM-10-style
  module. Must tell them apart by advertised name, not service UUID.
- **One connection at a time per device.** If the Redodo or Velit official app is connected,
  Juno won't connect (and vice versa). Close the other apps.
- **Foreground is the realistic mode.** Background scanning drops duplicate advertisements, which
  breaks Victron's continuous readout. Fine for a dashboard you look at.
- **Sideloading:** free Apple ID → app expires every 7 days (re-install from Xcode).
  Paid Apple Developer ($99/yr) → 1-year provisioning. Free is fine to start.
- **Crypto:** CryptoKit lacks AES-CTR; use CommonCrypto (AES-128-ECB to build the CTR keystream, XOR).

---

## 1. Victron SmartSolar MPPT — "Instant Readout" (passive, no connection)

Official Victron protocol; widely implemented (keshavdv/victron-ble, ESPHome, SignalK).

- Scan only, never connect. Read manufacturer data (company ID `0x02E1`, Victron).
- Payload after company ID (little-endian):

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | prefix (`0x10` record = product advertisement) |
| 2 | 2 | model ID (MPPTs ≈ `0xA040–0xA07E`) |
| 4 | 1 | readout type (`0x01` = solar charger) |
| 5 | 2 | IV / counter (LE) |
| 7 | 1 | first byte of key (quick wrong-key check) |
| 8 | N | AES-128-CTR ciphertext |

- **Decrypt:** AES-128, key = 16 bytes from VictronConnect. Counter block = `[iv_lo, iv_hi, 0×14]`,
  incrementing as a little-endian 128-bit int.
- **Decrypted solar record** (bit-packed, LSB-first):

| Bits | Field | Scale | N/A |
|---|---|---|---|
| 0–7 | charge state (0 off, 2 fault, 3 bulk, 4 absorption, 5 float, …) | — | 0xFF |
| 8–15 | charger error (0 = none) | — | 0xFF |
| 16–31 | battery voltage (signed) | ÷100 V | 0x7FFF |
| 32–47 | battery current (signed) | ÷10 A | 0x7FFF |
| 48–63 | yield today | ×10 Wh | 0xFFFF |
| 64–79 | PV power | 1 W | 0xFFFF |
| 80–88 | load current (9 bits) | ÷10 A | 0x1FF |

- **Getting the key:** VictronConnect → device → ⚙ → ⋮ → Product Info → enable
  "Instant Readout via Bluetooth" → "Instant Readout Details" → Show. If the iOS app doesn't
  expose it, the macOS VictronConnect stores keys in a local SQLite DB (query in victron-ble README).
- Key is fixed unless you reset Bluetooth settings on the controller. Hardcode it — it's your phone.

## 2. Redodo LiFePO4 battery — GATT poll (connect)

Reverse-engineered by community (aiobmsble / BMS_BLE-HA, csabaala/esphome-redodo-bms). LiTime-family BMS.

- Service `FFE0`, notify `FFE1`, write `FFE2` (write without response).
- Advertised names like `R-12…`, `RO-12…`, `P-12…`, `L-12…`; manufacturer ID `0x585A` also seen.
- **Poll command:** `00 00 04 01 13 55 AA 17` (every 10–30 s).
- **Response** (little-endian, ≥104 bytes, bytes 0–1 = `00 00`, total = byte[2] + 4, last byte = 8-bit sum):

| Offset | Type | Field |
|---|---|---|
| 12 (or 8 as u32) | u16 | pack voltage, ÷1000 V — **sources disagree, verify** |
| 16–46 | 16×u16 | cell mV (0 = unused slot) |
| 48 | i32 | current, ÷1000 A (+ = charging) |
| 52, 54 | i16 | cell temp, MOSFET temp (°C, verify scale) |
| 62 | u16 | remaining Ah ÷100 |
| 64 | u32 | capacity Ah ÷100 |
| 68 | u32 | heater on (bool) |
| 76 | u32/8B | protection/fault flags |
| 90 | u16 | SOC % |
| 92 | u32 | health % |
| 96 | u32 | cycles |

- No pairing/password in protocol. **Risk:** if a 6-digit Bluetooth password ("Bluetooth encryption")
  is set in the Redodo/LiTime app, third-party connections fail → remove it.
- Response may arrive split across notifications on iOS depending on MTU → buffer until length matches.

## 3. Velit diesel heater — GATT poll (connect)

Single source: dwestcott/velit-ble (ESPHome, reverse-engineered, tested on firmware 3.80 only).

- Service `FFE0`, write `FFE2`, notify `FFE1`. Names: `VELIT`, `VLIT`, `D30`. No pairing documented.
- **Command:** `55 | LEN | 00 00 00 01 | 00 00 00 2D | FUNC | DATA | CHK_hi CHK_lo`
- **Response:** `AA | LEN | master(4) | slave(4) | 53 46 | FUNC | DATA | CHK(2)`
  (author's own sample doesn't match this exactly — verify with capture).
- Checksum: `sum(all preceding bytes) & 0xFFFF`, big-endian.
- **Status (FUNC 0x0A, data 00) → 7 bytes:** fault, mode (1 manual / 2 thermostat), gear 1–5,
  set temp (raw, device unit), state (0 standby, 1 running, 2 cooling, 3 overtemp standby, 4/5 cleaning), power W, pump Hz×10.
- **Sensors (FUNC 0x0B, data 00) → 13 bytes, BE u16:** fault, voltage ÷10, fan RPM (unreliable),
  inlet temp, casing temp, outlet temp, altitude. Temps: °C mode `raw−50`, °F mode `raw−60`. `0xFFFF` = n/a.
  Unit detection: set temp 16–30 → °C, 61–86 → °F.
- **Control (phase 2):** `0x01` start (data 1 manual / 2 thermostat), `0x02` shutdown, `0x08` set temp
  (4–37 °C / 40–99 °F), `0x07` fan gear 1–5, `0x00` set mode.
- Fault codes 1–15: ignition fail, flame out, voltage, heat-exchanger temp, ignition sensor, outlet sensor,
  fuel pump, fan, inlet sensor, glow plug, ambient temp, altitude, fan blockage, CO, LIN comm.

---

## Open items to verify on the van (first build = BLE sniffer screen)

1. Heater advertises as `VELIT-VB52_FHJ/4/1` (confirmed 2026-11-29). Still confirm firmware, `FFE0` and frame/LEN format.
2. Battery advertises as `R-12280BNN200` (12V 280Ah, matches `R-12*`; confirmed 2026-11-29). Still verify voltage offset (12 vs 8) and that no BT password is set.
3. Victron key obtained 2026-11-29 (stored in docs/DEVICES.local.md, gitignored). Confirm readout type `0x01`.
4. Recommended tool before coding: **nRF Connect** (free iOS app) to see names/services/raw bytes.

## Sources
- https://github.com/keshavdv/victron-ble
- https://communityarchive.victronenergy.com/questions/187303/victron-bluetooth-advertising-protocol.html
- https://github.com/patman15/aiobmsble (aiobmsble/bms/redodo_bms.py)
- https://github.com/patman15/BMS_BLE-HA
- https://github.com/csabaala/esphome-redodo-bms
- https://community.home-assistant.io/t/esphome-redodo-jbd-bms-ble-monitor-for-12v-24v-batteries/989581
- https://github.com/dwestcott/velit-ble (PROTOCOL.md)

---

## Hardware verification — 2026-11-29 (Mac probe, `scripts/`)

**Victron — CONFIRMED.** Key decrypts. Model `0xA056` = SmartSolar MPPT 100/30, record type `0x01`.
Sample: Absorption, 14.19–14.22 V, +2.3–2.6 A, PV 36–37 W, 500 Wh today. New broadcast every ~1–3 s.

**Redodo — CONFIRMED.** One 105-byte notification per poll (no reassembly needed on Mac); 8-bit sum checksum valid.
- Pack voltage = **u16 @ 12** ÷1000 (matches cell sum exactly). u32 @ 8 is something else (~14.4 V, fluctuates).
- 4 cells @ 16..22. Temps @ 52/54 = raw °C (17). Remaining @62 = 286.71 Ah, capacity @64 = 286 Ah,
  SOC @90 = 100, health @92 = 104, cycles @96 = 18. Bytes 68–71 = `48 00 01 00` (not a simple heater bool).
- Current @48 read 0.000 A while Victron showed +2.5 A → likely loads consuming the solar at 100% SOC; re-verify under load.

**Velit — CONFIRMED framing.** Response = `AA LEN 00000001 0000002D 53 46 FUNC DATA CHK16`, LEN = total−2.
Writes with response worked. One notification per reply.
- Status `00 02 01 44 00 50 00`: thermostat mode, gear 1, set 0x44 = 68 (°F), standby, byte5 = 0x50 (80 — "power W" questionable in standby).
- Sensors: supply 0x0080 = 12.8 V (battery was 14.08 V — heater reading low or wire drop),
  inlet raw 146 → 86 °F (**confirmed accurate** by user — van closed up, >70 °F outside), casing 109 → 49 °F, outlet 99 → 39 °F. Formula `raw − 60 = °F` confirmed.
- Altitude: **246 confirmed correct** (2nd read). 1st read after connect was 4779 — glitch; discard first altitude after connect or values that jump.
- Firmware query: version bytes = FFFF; payload bytes 4–7 = `03 01 01 07` (possibly version).
