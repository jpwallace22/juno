# Juno Bluetooth probe (Mac)

A read-only Go tool for checking each van device's protocol from a Mac, before (and alongside) the app
and hub code. Nothing here changes a device setting: the only heater messages it sends are status
queries.

Run it with `task probe -- <command> [flags]` from the repo root (or `go run .` in this folder).

## Commands

| Command | Does | Connects? |
|---|---|---|
| `scan` | Lists nearby Bluetooth devices, strongest signal first | No |
| `victron` | Decrypts and decodes the SmartSolar's Instant Readout broadcasts | No |
| `battery` | Connects to the Redodo battery and polls its BMS 3 times | Yes |
| `heater` | Connects to the Velit heater and reads status, sensors and firmware | Yes |

## Flags

| Flag | Default | Meaning |
|---|---|---|
| `-t` | 30s | How long to scan or listen |
| `-name` | `R-12` for `battery`, `VELIT` for `heater` | Advertised-name prefix to connect to |
| `-key` | `JUNO_VICTRON_KEY`, then `victron.local.key` | Victron Instant Readout key, 32 hex characters |

## How `battery` and `heater` talk to a device

Both use the same generic module: service `FFE0`, notify on `FFE1`, write on `FFE2`.

```mermaid
sequenceDiagram
  participant P as Probe
  participant D as Battery or heater
  P->>D: scan for the name prefix, connect
  P->>D: discover FFE0, subscribe to FFE1
  loop each read
    P->>D: write the poll or status query to FFE2
    D-->>P: notify on FFE1 (one frame per reply)
    P->>P: check length and checksum, decode, print
  end
  P->>D: disconnect
```

Frame formats are in [`docs/RESEARCH.md`](../docs/RESEARCH.md).

## Tests

`go test ./...` in this folder (no hardware needed):

| Test | Checks |
|---|---|
| Velit frame | Command framing and checksum |
| Velit parse round trip | Status and sensor replies decode back to what was encoded |
| Redodo poll checksum | The poll command's checksum byte |
| Victron decrypt and parse | AES-CTR decryption and the solar record against a known capture |

## Notes

- **Bluetooth permission:** on first run macOS asks to let your terminal use Bluetooth. If it fails with
  "timeout enabling CentralManager", allow it in System Settings → Privacy & Security → Bluetooth.
- **One connection at a time:** close VictronConnect and the Redodo and Velit apps on your phone first,
  and quit Juno, or the battery and heater won't accept the probe.
- **Key file:** `victron.local.key` holds the Victron key and is gitignored.
