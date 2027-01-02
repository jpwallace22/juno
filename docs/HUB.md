# The hub

An ESP32 with a 7-inch touchscreen on the van's wall. It is the only thing that talks to the devices, and it decides what
every reading means. The phone, the watch and its own screen show its answers.

How it fits with the rest is in [`ARCHITECTURE.md`](ARCHITECTURE.md), what it says to the apps and the server in [`MESSAGES.md`](MESSAGES.md), the devices' own protocols in
[`DEVICES.md`](DEVICES.md), and what it notifies about in [`NOTIFICATIONS.md`](NOTIFICATIONS.md).

## What it reads

| Device | How | How often | Counts as old after |
|---|---|---|---|
| Battery, heater | Bluetooth connection, one at a time each | Every 5 s while watching, else every 5 min | 5 min |
| Solar | Bluetooth broadcast | About every second | 1 min |
| Roof fan | Bluetooth broadcast; a connection for presses | About every second | 1 min |
| Propane, fridge | Bluetooth broadcast | About every minute | 2.5 min |
| Space Beam (the dish) | HTTP on the van's Wi-Fi | Every 5 s while watching, else every minute; its history every 15 min | 2 min 10 s |
| Space Beam's data usage | Starlink's account service, over the internet | Every 15 min while Space Beam is online | 35 min |
| Air (CO₂), tilt | On its own I2C bus | Every 5 s; every second | 15 s; 5 s |

What a reading means (levels, "warm", the words for when the battery runs out, fault wording, how long it stays fresh) is all in
`firmware/lib/core/src/readings.h`. Nothing else may decide it.

## Hardware

| Part | Facts |
|---|---|
| Board | Waveshare ESP32-S3-Touch-LCD-7: ESP32-S3N16R8, 16 MB flash, 8 MB PSRAM, 800×480 IPS, GT911 touch |
| Power | USB-C, 5 V only, about 450 mA with the backlight on. Fed from the battery through a fused 12 V to 5 V converter, on a circuit separate from Starlink's |
| Backlight | On or off only, through the CH422G expander. No dimming |
| I2C socket | VCC (3.3 V), GND, SDA = GPIO8, SCL = GPIO9. Shared by touch (0x5D), the expander (0x20–0x27, 0x30–0x3F), CO₂ (0x62) and tilt (0x68) |
| CO₂ sensor | SCD41. Needs room air and constant power: it calibrates itself on fresh air every few days |
| Tilt sensor | MPU-6050 (GY-521), fixed so it moves with the van. "Set as level" stores its zero |
| USB ports | Both face left. The one marked UART1 is the console and flashing port |
| Mount | Four M3 inserts, 126.2 mm apart horizontally. Hold it by the glass edge, never the board. The touch ribbon needs room above |
| Rated | 0–65 °C |

The fan's board is a VanTurtle Smart Controller (ESP32-C3) with our own firmware in `fan-board/`. See [Roof fan](#roof-fan).

## How the code is laid out

| Where | What |
|---|---|
| `firmware/lib/core` | Every decision and all the wording, in plain C++ with no hardware calls, tested on the Mac |
| `firmware/lib/juno` | The device decoders |
| `firmware/lib/fanlink` | The messages shared with the fan's board, compiled into both |
| `firmware/src` | Hardware and wiring: Bluetooth, Wi-Fi, the server link, the screen, flash |

```mermaid
flowchart LR
  SCAN[Bluetooth scan] --> STATE[("State<br/>(state.h)")]
  GATT[Battery and heater links] --> STATE
  FAN[Fan task] <--> STATE
  DISH[Dish] --> STATE
  SENS[CO₂ and tilt] --> STATE
  STATE --> HIST[(7-day history)]
  PHONE[iPhone, over Bluetooth] -->|weather| INS["Insights: when the battery<br/>runs out (kept in flash)"]
  HIST --> INS
  STATE --> PROB[Problems]
  STATE --> MSG[Snapshot]
  STATE --> SCREEN[Screen]
  HIST --> MSG
  MSG --> BLE[Bluetooth to the apps]
  MSG --> UP[Server link]
  PROB --> UP
  PROB -->|Space Beam off| BLE
```

| Task | Does |
|---|---|
| Main loop | Almost everything: the Wi-Fi radio, app link, every command as it comes, history, problems, the weather, console, and what goes in flash |
| `internet` | The server's socket and the dish: up to 13 s to reach one and 12 s for the other, so never in the main loop. What the server sends waits a moment for the main loop, and answers go back the same way. Behind everything else, with its stack in PSRAM, so it must not write flash. It lets go of its socket before the Wi-Fi goes off, and when an update starts |
| `devices` | The battery's and heater's connections, readings and heater commands: seconds each, so never in the main loop, where a fan command would wait for them. A heater command goes before the next connection and the next reading. Its stack is in PSRAM, so it must not write flash |
| `screen` | The only code that may touch LVGL. Its stack is in PSRAM, so it must not write flash: a setting changed on it is saved by the main loop |
| `fan` | The fan's connection and presses, so a slow heater command never delays them. Only one connection can be made at a time, so it and `devices` take turns with the radio (`radio.h`): one being made is finished (5 s if that fails), then a press goes before a reading, whoever asked first |
| `usage` | Asks Starlink for the data usage, behind everything else. Its stack is in PSRAM too ([Data usage](#data-usage)) |
| NimBLE host | Scan and connection callbacks. Keep them short, and keep no pointer to an advert |

Shared state is `hub::state`, always read and written under `stateMu`.

## Watching and idle

The battery and heater accept one connection at a time, so whoever holds it locks out the makers' apps.

| Mode | When | Battery and heater |
|---|---|---|
| **Watching** | An app is open (over Bluetooth or the server), or the hub's screen is on | Held, and read every 5 s |
| **Idle** | 30 s after the last watcher leaves | Visited every 5 min, free in between |

If a maker's app has the device, the hub's try fails and is repeated: after 15 s when watching, at the next visit when idle.
The rule is `lib/core/src/modes.h`. Console `mode` says who is watching; `idle` goes idle now.

## Commands

A command asks for a state ("Manual, speed 6"). It comes from the hub's screen or console, or from an app over Bluetooth or through the
server, and `requests.cpp` takes them all. Nothing is limited or checked: the devices have their own safeties.

- **Heater:** a press changes what's wanted of it (`firmware/lib/core/src/heater_target.h`), and goes on [the list](MESSAGES.md#presses) everyone sees. The `devices` task sends one frame
  at a time, for on or off, then mode, temperature and gear, and reads the status each second until it shows, for up to 8 s: the heater reports its old state for about 3 s.
  - **What's wanted is looked at again each second,** so "off" goes out while it's still starting.
  - **A part it already shows isn't sent, and one that didn't take isn't sent again:** `no change`. A set temperature or gear it isn't going by (off, or in the
    other mode) may not show, so that isn't a failure.
  - **Then it's let go,** so a heater changed later by its own remote is left alone.
  - An update or a console `restart` waits until nothing is wanted.
- **Fan:** taken or refused at once, and carried out after. `busy` in the snapshot shows it's still getting there, and its press on the list how it ended.
- **Offline:** the server answers `van-offline` at once and never queues a command, so nothing moves hours later.

## Roof fan

The fan is a MaxxAir MaxxFan Deluxe 7500K. Its board plugs into the wall-panel port and presses the fan's own buttons. The
board holds no state: it presses, and reports volts, amps and the Auto light. Modes, timer, retries and what to press next
are the hub's (`firmware/lib/core/src/fan.h`).

| Mode | Fan | Lid | Air |
|---|---|---|---|
| Off | Stopped | Closed | |
| Vent | Stopped | Open | |
| Auto | Its own thermostat decides | Its own thermostat decides | Out to start with |
| Manual | At your speed | Open to start with | Out to start with |

Most buttons are toggles, so the hub has to know where things stand:

| What | How the hub knows |
|---|---|
| Running, speed | Measured from the power draw, against a one-minute calibration (console `fan calibrate`, which **runs the fan**) |
| Auto | Read from the fan's Auto light |
| Set temperature | Counted from 78 °F, where holding Auto for 3 s puts it |
| Lid | Known each time the fan starts or stops in Manual; its motor shows when it moves with the fan stopped |
| Air direction | Out on entering Auto; counted otherwise |

- **It can be wrong** if someone uses the keypad or remote to reverse the air, change the temperature, or move the lid while the
  fan runs. **Resync** takes the fan through its known points and back.
- **The latest request wins.** The press under way finishes, then the hub heads for the newest request.
- **A press that can be measured is tried once more** if it didn't work, then given up with "no change". One that can't be
  measured is never repeated: a second press could undo the first.
- **If the board doesn't answer,** the request is dropped with "fan not responding".
- **The timer** is the hub's and survives a restart. At zero it's the same as tapping Off, and it keeps trying until the fan is off.
- **After a hub restart** it presses nothing until asked, apart from an expired timer.

**The board.** The hub keeps a connection to it open, since opening one takes 2 to 4 s. Presses are numbered, so after a
dropped connection the hub asks which was done last and doesn't press again. The board obeys only someone with the shared
secret, times every release itself, and lets go of everything when it starts. Messages: `firmware/lib/fanlink/src/fanlink.h`.

**Updating it:** `task fan:deploy`. Its Wi-Fi is off until asked over Bluetooth, then on for ten minutes. A new version goes
back to the old one unless, within ten minutes, it has been on the Wi-Fi and been asked for an update again.

## Space Beam and the server

Offline is normal: Starlink is off unless someone switches it on.

1. Off the network, the Wi-Fi radio is off. Once a minute the hub scans for the van's network and joins it if it's there.
2. Once the internet has set its clock, it opens one outgoing WebSocket to the server. It retries every 15 s, and notices a dead
   connection in about 25 s.
3. It sends what the server is missing: history and log lines. Settings and what's wrong now go whole.
4. It then sends a snapshot every 15 min, or every 5 s while someone is watching remotely.

Nothing can connect in from the internet. On the van's own Wi-Fi the hub answers as `junohub.local`, for its console and updates.

### Data usage

Starlink's own count for the billing month, the one its app shows, without low-speed data. The dish doesn't know it, so the hub
asks Starlink's account service (`data_usage.cpp`; what it answers is in [`DEVICES.md`](DEVICES.md#starlinks-account-service)).

- **A saved sign-in** gets 15 minutes of access each time. If Starlink sends a newer one along, the hub saves it. It's in a flash
  partition of its own, never in the settings (those go to the server and the phone), the log or a message.
- **How long it lasts isn't known.** Refused twice in a row, it has ended: a notification, "Sign-in expired" beside the figure, and
  the figure stays with its age. The hub then tries every 6 h.
- **A new one:** sign in at starlink.com in a browser, open the developer tools' Network tab, reload, and copy the `Cookie`
  request header of the page itself. Then `task hub:sign-in`, on the van's Wi-Fi. It checks the sign-in, sends it and clears the clipboard.
- **It has its own task**, behind everything else and with its stack in PSRAM: waiting for the internet in the main loop would hold up
  a command. That task must not write flash, so the main loop saves the sign-in.
- The figure is forgotten when its month ends, and at a restart until Starlink has been asked again.

## History

- One row a minute for 7 days: the columns are in [`MESSAGES.md`](MESSAGES.md#history-row). A reading that was old is stored as unknown.
- The graphs are the last 24 hours. Solar also has one of today alone, 5 AM to 9 PM, as high as the most watts in the 7 days kept (`solarToday` in `sample.h`). The lows, highs and solar's total are since midnight by the hub's time zone. All are worked out here
  and sent, so every screen shows the same. After a power cut there are no lows, highs or total until the internet gives the time.
- **Energy used** is solar's watts less those going into the battery, each minute, added up since midnight. That holds because only solar charges the battery. The two aren't read
  at the same instant, so a minute can come out a little below 0. It's kept that way, or every day would come out high. It counts the charger's own losses, and can't say which device used it.
- **Space Beam's watts** are the average of the last 15 minutes the hub read from it, kept in each row until the next read. So the energy
  adds up, but up to 15 minutes late. Unknown once that read is over 20 min old.
- History, the log and the clock **survive a restart** (not a power cut) in memory the start-up leaves alone. They're checked on
  the way back, and dropped if anything doesn't add up. After a power cut the hub asks the server for its history.
- If two unplanned restarts in a row restored kept data, the hub starts fresh, in case the data is the cause. Console
  `keep off` turns keeping off.
- Changing the shape of a row or a log line means raising `kKeptLayout` in `lib/core/src/kept.h`. The first start
  after that drops all three, and any row or line the server hasn't had is lost: install it while the server is up to date.

## Weather

The next 10 days' cloud and sun by the hour, which the iPhone brings ([`MESSAGES.md`](MESSAGES.md#weather)), for working out [when the battery runs out](#when-the-battery-runs-out).

- **Held** in PSRAM, about 500 bytes. A new one replaces the old one whole. Past its last hour the hub knows nothing, and doesn't guess.
- **Saved** to flash by the main loop, so it survives a restart and a power cut. Never in the same pass it arrived in, nor while a press for the heater or fan is under way. The log says how long
  each save took.
- **The settings come first.** They, the problems and the fan's state share 20 KB of flash (`nvs`) with it, so it's saved only if 4 KB stays free. Otherwise it's kept in memory, with a warning.
- Taking one in uses under 5 KB of internal RAM for a moment. The JSON of everything an app sends is taken apart in PSRAM.
- Console `insights` shows its age and the hours left, and never the sun's height, which gives away where the van is.

## When the battery runs out

Once a minute the hub plays the next 240 hours forward, what the panels should make less what the van should use, from what's in the battery now. The answer is that it doesn't run out, or a day and hour, or that
it can't say: ∞, "Thu 3 AM" or a dash on every screen, amber from 72 h away and red from 24 h ([`MESSAGES.md`](MESSAGES.md#when-it-runs-out)). The code: `panel_model.h`, `use_model.h` and `run_out.h` in `firmware/lib/core/src`, tested on invented days; `insights.cpp` brings them together.

**It counts down to 10 %,** which is empty for this battery. At 10 % or less it counts down to 0 %, until the battery is over 12 % again.

**The panels** lie flat, so their watts follow the sine of the sun's height, but fall away faster than it when the sun is low. The watts are the sine, times a figure for how high the sun is (10 steps), times one for
how cloudy it is (4 steps). The cloud is Apple's total: low and middle cloud alone predicted no better.

- They're measured only by hours when the charger was in bulk throughout, so the battery took all they gave. Rows from before the history kept the charger's state count at 98 % or less.
- An hour counts by how high its sun was, as a few watts either way mean little in a dim one. The newest always counts at least a tenth, so it never stops learning.
- A height never measured uses the nearest that was, and a cloud never measured the worst that was. With no hour measured at all there's no answer.
- After two such hours, the rest of today is scaled by how today compares with what was expected.
- **A head start:** the hub asks the phone for the weather of the days before its first measured hour, as far back as the history goes, and measures the panels by those hours too. The use needs no weather.

**The use** is a rolling average of the total, whatever is using it, from hours with at least 50 good minutes. The battery and the charger are read a moment apart, so a minute can be off either way; it evens out over the hour. Two figures are learned:

- **The usual for each hour of the day.** The newest day counts 30 % (the first few, more), so about two thirds of it is the last 3 days.
- **How far above or below that the last 24 hours were.** It's added to the hours ahead, fading over 48 hours. All 24 count alike, so a quiet night isn't taken for leaving, nor a busy evening for a heavier life.

Every hour moves both in proportion, once it's over: an odd one a little, several heavy days a lot. Nothing changes the moment something is switched on. Moving in, leaving or a new habit is mostly there after a day.
An hour of the day never seen counts as the average of the others, and with less than a day seen there's no answer. After a new start it learns from the 7 days of history.

**The answer holds steady.** Going between "doesn't run out" and a time has to last 10 min. To say it doesn't run out takes at least 5 days of forecast.

**What's learned** is two records of under 500 bytes together, the panels and the use, each with its own version: changing how one works must not cost the other, as the panels take a week of sun to measure. They're held in PSRAM and saved to flash after an hour that changed them, by the same rules as the weather. A record that's damaged, or from another version, is dropped with a warning and learned again.

**In the log,** all starting `insights:`, enough to judge it by a month later:

| When | Line |
|---|---|
| The hub starts | The versions of the rules it goes by, and whether the panels are measured |
| The answer changes | The answer, with the battery's level, the use and the panels' energy expected over the next 24 hours, and the weather's age |
| 8 PM | What the battery should be at 8 AM the next morning, and two and four mornings after that; and the same totals |
| 8 AM | What it was, with how far off the panels and the use had been, an hour ahead |

The panels' figures are on the console only: with the watts of an hour they give the sun's height away.

## Settings

The hub owns them: one JSON object in flash, listed in [`MESSAGES.md`](MESSAGES.md#settings). Each edit raises its version `v`
and notes when each setting was changed. An edit made before the hub knows the time is dated once it does, if that's in the same run.
The server keeps a copy that can be edited while the hub is offline. When it's back the two are
[combined](MESSAGES.md#two-copies-of-the-settings).

After a propane refill, console `propane full` makes the present level 100 %.

## The screen

`display.cpp` runs the panel and LVGL, each page has a file of its own, and `lib/core` decides what a page says. The design is
in [`DESIGN.md`](DESIGN.md).

- The panel keeps three pictures: the dashboard always, and the two other pages used last. A kept page shows at once and is
  brought up to date in place. Any other is drawn out of sight first.
- It goes dark after the time in Settings (2 min unless changed). The touch that wakes it presses nothing else.
- **Leveling started from the phone** wakes it on the Level page, once. At the end it goes back to the dashboard, unless someone changed page, it went
  dark, or the page was open already.
- Only change a label when its text differs: LVGL redraws it even for the same value.
- **A card's backdrop** (`Backdrop` and `Skyline` in `ui.h`) is plain rectangles and one triangle a step, in opaque colours. LVGL fades each triangle within its own
  bounds, so a gradient over a shape made of them shows as stripes: Inside's ground is one fading rectangle, and what's above the line is painted over it in the
  background's colour. Corners are drawn round, not clipped, as clipping needs a layer.
- **A finger on a graph** ([`DESIGN.md`](DESIGN.md#a-finger-on-a-graph)) is `ui.h`'s `GraphTouch`: a new graph says where its readings are and what to write
  (`lib/core/src/graph_touch.h`), and gets the rest.

## Updates

`task hub:deploy` over the van's Wi-Fi takes about two minutes; the screen is dark meanwhile. **A new version has to prove itself**
by reaching the server. On Wi-Fi for 10 min without managing it, it goes back to the old one. If Starlink goes off first, it
keeps running and the next restart goes back.

`task hub:deploy:usb` over USB is for a hub that can't be reached.

| Build | For |
|---|---|
| `waveshare`, `waveshare-ota` | The van |
| `bench` | A desk: made-up devices, no Wi-Fi, and a name of its own so it never answers for the real hub |

## Seeing what happened

| Question | Where |
|---|---|
| What happened, and when | `task logs`: lines from the hub, server, phone and watch, 100 days |
| What became of a tap | `task trace` lists the last day's commands; `task trace -- 3fa9c1d2` follows one |
| Restarts, memory, Wi-Fi signal | `task logs -- -health`, a sample every 5 min, then the lowest memory of each build |
| Why it crashed | `task crash`: the crash report as source lines |
| What held up a press | `waits:` lines, once an hour; console `waits` for the hour so far |
| What it's doing now | Its console: `task hub:console`, then `help` |

- **Log lines** (`hub::log`) are kept while offline, up to 2,000 (about a week offline as it's usually used), and sent later with their own times.
  Each is at most 149 characters. The apps keep 1,000 each. When one fills up the oldest go, and a line says how many.
- **An app's visit** reads `app: opened`, `way to the hub: …`, `app: closed`. `app: started` with no `opened` after it: iOS started Juno in the
  background. The hub's `mode: watching (…)` says who keeps it busy, and its disconnect line who left; a glance is the watch's complication.
- **Leveling on the phone** logs its start and end on both sides, with how many readings there were and the longest gap, and any gap over 3 s as it
  happens. A gap on the phone alone is Bluetooth or iOS; one on the hub too is its main loop or the sensor.
- **A command's lines** all start `cmd 3fa9c1d2:`, the first 8 characters of its `id`, on every side. Ones from the hub's own screen and
  console get an id too. A fan request that replaces another says so, since the presses are then the new one's.
- **The fan's board** has no way to the server. It keeps its last 8 events (why it started, its power sensor lost, a failed update) and
  tells the hub when they connect: `fan board:` lines.
- **Crash reports** are saved to flash by the chip and logged at the next start. Every installed build is kept in
  `firmware/builds` by its fingerprint for 30 days, which is how `task crash` finds the right source lines.
- **Memory** is noted every 15 min in a 24-hour record that survives a crash, as `memory:` lines. The first time less than 40 KB of internal
  RAM is free, there's a warning. After installing a build, compare its lowest with the one before's, once it has been up as long.
- **The watch's background refresh**, for its complication, gives up after 12 s in all: watchOS kills an app that takes 15. Ordinary ones are logged only on
  the watch. `background refresh didn't end` is one cut off, by watchOS, a restart or an install; `watchOS ended it` is one it warned about in time.
- **The longest waits** of the hour go to the log if any passed 250 ms: one pass of the main loop, with its slowest part; getting the radio, for a
  press and for a reading; one turn with it; and a command, from arriving to its first write to the device.
- **A watchdog** restarts the hub if the main loop, the `devices` or `internet` task or the screen hangs for 60 s.

The console can also cause things on demand, so nothing has to be waited for: `problem raise KEY`, `test watchdog`, `ble retry`,
`wifi cycles N`, `scan cycles N`, `fan stress N`, `screen page NAME`, `screen stress N`. **Its `heater …`, `fan {…}` and
`fan calibrate` commands, and `touch hold` on a control, work the real devices.**

## Things that have bitten us

**Code tested on the Mac**
- Fast there isn't fast here. A loop counting back to 1970 took a Mac a moment and kept the hub from starting. Test how long a fresh start takes, not only what it answers.

**Bluetooth**
- Register the app service before scanning starts, or NimBLE stops the hub at boot.
- Fill in NimBLE's own copy of the broadcast too (`ble_advert.h`). It rebuilds the broadcast from that after a failed connection;
  left empty, no phone could find the hub.
- Keep the scan's results (`setMaxResults(0xFF)`). Set to keep none, stopping the scan freed an advert a callback was still reading.
- Scan passively. Active scanning made the coin-cell sensors answer every scan and drained them.
- Only the van's devices pass the radio's filter. A new device needs its address in `firmware/include/secrets.h` and in `kKnownMacs`.
- iOS keeps the phone's connection while Juno is updated or restarted, and the hub never notices. Juno signs in again on it, but only once
  iOS says Bluetooth is on: anything sent earlier is dropped, and Juno sat on "connecting" until the link was lost.
- Reach: the hub transmits at 20 dBm, the chip's most, but that doesn't help it hear the phone. Each `ble: client number …
  disconnected` line gives the signal the hub heard, last and weakest.
- The phone decides when a silent link is lost (0.72 s for an iPhone). Asking for longer is refused below 6 s (Apple's Accessory Design
  Guidelines), and that long, a tap could go into a dead link.
- Every Bluetooth message and reply takes its buffers from NimBLE's first pool, `msys_1`, never the second. When it's empty, NimBLE refuses
  what a phone writes ("Resources are insufficient"), unread. The same disconnect line gives the fewest ever free, and
  the longest a message took. So the hub sends a chunk only while the pool has room for it and 8 more, and does other work until then.
- NimBLE uses task notifications for its own replies. Never use them on a task that writes to a device.
- NimBLE is pinned and patched: read `firmware/patches/README.md` before changing its version.

**The internet**
- Anything that waits for the internet in the main loop holds up every command, so it belongs in the `internet` task. Reaching the server is limited to 3 s to connect and 10 s
  to agree on encryption (`platformio.ini`); the library's own 120 s for that is past the watchdog's 60. Looking up the server's address
  isn't limited by either.

**Memory and the screen**
- Internal RAM is what runs out. TLS and NimBLE are set to use PSRAM (`platformio.ini`); big buffers belong there too, and a screen's: LVGL's own
  memory (`lv_malloc`) already is. The panel's two bounce buffers stay internal, so that it never waits on PSRAM.
- A task's stack can go there too (`xTaskCreatePinnedToCoreWithCaps`), if the task never reads or writes flash. ESP-IDF stops the hub if it does.
- Changing `custom_sdkconfig` rebuilds the framework, which takes about 10 minutes once. PlatformIO knows it's built by `firmware/sdkconfig.defaults`,
  which it writes (git ignores it): without that file, as in a new checkout, it rebuilds. CI caches the two together
  (`firmware.yml`), with the libraries of our two chips only.
- Stop the screen before writing an update or restarting. Left running, the panel can hang the restart.
- Moving an LVGL object to the front redraws its whole parent, and a whole screen takes about a quarter of a second. What has to stay
  above a page goes on `lv_layer_top()`.

**Sensors and USB**
- Check that an I2C device answers before reading its registers. A failed read breaks the transfers after it.
- One miswired sensor freezes the whole bus, touch included.
- Opening the USB serial port resets the board, and only the first session after a reset shows anything. Use the Wi-Fi console.

**Time**
- `millis()` wraps after 49 days. Use `nowMs()`, which is 64-bit.
