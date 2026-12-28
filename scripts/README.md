# Juno Bluetooth probe (Mac)

A Go tool for checking each van device's protocol from a Mac, for protocol work. It only reads, except for `fan`: the only heater messages it sends are status queries, and it
never sends the hub a command unless you give one (`hub '{"mode":"vent"}'` **works the real fan**).

**`fan press`, `fan do`, `fan times` and `hub '{…}'` press the real fan's buttons.** Someone may have their hands in it: check first.

Run it with `task probe -- <command> [flags]` from the repo root (or `go run .` in this folder).

## Commands

| Command | Does | Connects? |
|---|---|---|
| `scan` | Lists nearby Bluetooth devices, strongest signal first | No |
| `victron` | Decrypts and decodes the SmartSolar's Instant Readout broadcasts | No |
| `battery` | Connects to the Redodo battery and polls its BMS 3 times | Yes |
| `heater` | Connects to the Velit heater and reads status, sensors and firmware | Yes |
| `hub` | Connects to the hub's Juno service: reads `glance`, signs in with `hello`, prints each message for `-t` | Yes |
| `fan` | Prints the fan board's broadcast | No |
| `fan press`, `fan do`, `fan times` | **Presses the real fan's buttons** | Yes |
| `fan timing` | Changes how long the board holds a press | Yes |
| `fan update`, `fan proven` | The board's Wi-Fi for an update, and waiting for the new version to prove itself (`task fan:deploy`) | Yes |
| `fan stranger` | Checks the board hangs up on a stranger | Yes |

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

Frame formats are in [`docs/DEVICES.md`](../docs/DEVICES.md).

## How `hub` talks to the hub

The hub's Bluetooth service for Juno ([`docs/MESSAGES.md`](../docs/MESSAGES.md#over-bluetooth)). The key comes from
`JUNO_BLUETOOTH_KEY`, else `firmware/include/secrets.h` (`BLUETOOTH_KEY`), and is never printed.

```mermaid
sequenceDiagram
  participant P as Probe
  participant H as Hub
  P->>H: scan for the Juno service, connect
  P->>H: read glance (34 bytes, no session)
  P->>H: subscribe to tx
  P->>H: hello (client "probe"), framed into chunks on rx
  H-->>P: prove (checked: is it our hub?)
  P->>H: proof
  H-->>P: welcome, then snap
  loop every 5 s
    H-->>P: snap (chunks joined, one line printed)
  end
  P->>H: disconnect after -t
```

## Tests

`go test ./...` in this folder (no hardware needed):

| Test | Checks |
|---|---|
| Velit frame | Command framing and checksum |
| Velit parse round trip | Status and sensor replies decode back to what was encoded |
| Redodo poll checksum | The poll command's checksum byte |
| Victron decrypt and parse | AES-CTR decryption and the solar record against a known capture |
| Signing in | Both proofs and the seals, against the examples the hub and the apps are tested with |
| Hub framing round trip | Splitting and joining messages at several chunk sizes, same rules as the hub |

## Notes

- **Bluetooth permission:** on first run macOS asks to let your terminal use Bluetooth. If it fails with
  "timeout enabling CentralManager", allow it in System Settings → Privacy & Security → Bluetooth.
- **One connection at a time:** close VictronConnect and the Redodo and Velit apps on your phone first,
  and quit Juno, or the battery and heater won't accept the probe.
- **Key file:** `victron.local.key` holds the Victron key and is gitignored.
