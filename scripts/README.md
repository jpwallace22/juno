# Juno BLE probe (Mac)

Read-only Go tool to check each van device's protocol before writing the iOS app.
Nothing here changes a device setting: the heater commands it sends are status queries only.

```sh
cd scripts
go run . scan                 # list nearby devices, strongest signal first
go run . victron              # decode the SmartSolar Instant Readout (uses victron.local.key)
go run . battery              # connect to R-12… and poll the Redodo BMS 3 times
go run . heater               # connect to VELIT… and query status/sensors/firmware
go test ./...                 # protocol unit tests (no hardware)
```

Flags: `-t 30s` (scan/listen time), `-name PREFIX`, `-key HEX`.

- First run: macOS asks to allow your terminal app to use Bluetooth. If it fails with
  `timeout enabling CentralManager`, enable it in System Settings → Privacy & Security → Bluetooth.
- Close VictronConnect / the Redodo / Velit apps on your phone first. Each device accepts only one connection.
- `victron.local.key` holds the Victron key and is gitignored.
