# Messages

What the hub, the server and the apps say to each other. It's all JSON with its type in `t`, the same over the server and over
Bluetooth. Times are Unix seconds unless it says otherwise.

**Only ever add.** The hub, server and apps are updated at different times, so new fields are optional and nothing is renamed
or reused. The steps are in the `/hub-message` skill.

| Written in | File |
|---|---|
| The hub (C++) | `firmware/src/messages.cpp`, `firmware/lib/core/src/link_session.h` |
| The server (TypeScript) | `server/src/protocol.ts` |
| The apps (Swift) | `JunoKit/Sources/JunoKit/VanSnapshot.swift`, `JunoKit/Sources/JunoKit/HubProtocol.swift` |

```mermaid
sequenceDiagram
  participant App as Juno
  participant Srv as Server
  participant Hub
  Note over App,Hub: Away, Space Beam on
  Hub->>Srv: hello
  Srv-->>Hub: welcome (what it already has)
  Hub->>Srv: hist, log, problems it lacks
  App->>Srv: opens /app
  Srv-->>App: state (the last snapshot)
  Srv->>Hub: live on
  Hub->>Srv: snap, every 5 s
  Srv-->>App: snap
  App->>Srv: cmd
  Srv->>Hub: cmd
  Hub-->>Srv: snap, each time the press moves on
  Srv-->>App: snap
  Note over App,Hub: In the van, over Bluetooth
  App->>Hub: hello
  Hub-->>App: prove
  App->>Hub: proof
  Hub-->>App: welcome, settings, snap, day, problemKinds
  Hub-->>App: snap, every 5 s
  App->>Hub: cmd
  Hub-->>App: snap, each time the press moves on
```

### Bluetooth or the server

Bluetooth is preferred: it's direct, and needs no router, Space Beam or internet. The phone and the watch (`HubSession` and `LinkChoice` in JunoKit):

- **Opening:** it tries both at once and uses the first one up. Once Bluetooth is signed in it uses that, and closes the server's live view.
- **Bluetooth drops,** or is silent for 12 s: the server, straight away. It goes back once Bluetooth has held for 10 s, or at once if the
  server can't reach the hub.
- **A command goes one way only.** If the hub is [lost](#here-lost-not-known) that way it takes the other, and if it's lost both ways it fails
  at once. Nothing is kept to send later.
- **How a press went** is in every snapshot ([Presses](#presses)), so it comes by whichever way is open. Before the live view is open the phone
  sends with `POST /cmd`, as the watch does (`Juno/ServerRoute.swift`).
- **A dead live view:** after 8 s with nothing heard, or on a change of network, the phone pings the server. With no answer in 4 s it opens a
  new one (`QuietCheck`).

`task logs -- -src phone` shows how long the live view took to open. The watch can't use WebSockets: in place of the live
view it asks for `/snapshot`, on opening and every 5 s until Bluetooth is up, or each second while a press of its own is under way, and for `/day` once a minute. It lets go of Bluetooth when it closes, so each opening signs in
again, about 2 s.

## Server endpoints

Each needs `Authorization: Bearer <token>`: the hub's token for `/hub`, the van's for `/van` and for reading `/logs`, the app's for the rest.
None is ever sent over Bluetooth, where anyone near could hear it. The van's is one of its own, so what shows the readings doesn't open the doors.

| Endpoint | Does |
|---|---|
| `GET /hub` | The hub's WebSocket. A new one replaces the old |
| `GET /app` | The phone's WebSocket. Opening it turns `live` on; 30 s after the last one closes it goes off |
| `GET /snapshot` | As [`state`](#server-to-phone). For the watch, the complication and hub status. It counts as watching, so `live` goes on, and off 30 s after the last one. With `?once` it doesn't: for a reading in the background |
| `GET /history` | `rows` after `since` (a Unix minute), at most 7 days' worth. Or with `at`, up to 100 minutes in order, separated by commas: the last row up to each, as far back as the one before it, or null |
| `GET /history/spans` | One column (`col`, its number in a [row](#history-row)) between each two minutes of `at`, as above. `spans`: `n` (rows that had it), `lo`, `loAt`, `hi`, `hiAt`, `sum`; just `n` 0 if none did. For a past day's low, high and total |
| `GET /day` | The hub's latest [`day`](#day), without `t` |
| `POST /cmd` | A command (`heater` or `fan`). Answers `{"t":"sent"}` as soon as it's passed on, and how it went is in [`presses`](#presses); or with [`refused`](#server-to-phone). `made` as in [a press's time](#a-presss-time). For the watch, which can't use WebSockets, and the iPhone's widget |
| `PUT /settings` | Changes the fields given in the hub's settings and sends them on. Answers with the new `v`. `notifySet` changes [single switches](#two-copies-of-the-settings) |
| `POST /van` | Works the locks or the engine ([The van](#the-van)) |
| `GET /van` | What the server knows of the van. `?id=`: with how that press went |
| `GET /logs` | `lines` from `since` to `until`, at most 5,000 |
| `POST /logs` | An app's own lines: `src` (`phone` or `watch`), `boot` (its queue's name), `lines` as in the hub's `log`. Answers `upTo`, the last id it has; the app then drops those |
| `GET /health/history` | `samples` of the hub's health from `since`, one every 5 min |
| `GET /problems` | The notification catalogue (`kinds`) and the problems open now |
| `POST /devices` | A phone registering for push: `install`, `token`, `env` |
| `POST /devices/seen` | Juno was opened on that phone: its badge goes to zero |
| `POST /notify/test` | A test notification to every phone |

**What the server keeps:** the latest snapshot, 100 days of history, 100 days of logs (at most 250,000 lines) and health samples,
the hub's settings, and which phones were told about which problem or press, for 30 days after it. It has to stay on Cloudflare's free plan, so live snapshots
are saved at most once a minute.

## Hub to server

| `t` | Carries | When |
|---|---|---|
| `hello` | `boot` (random per start), `fw`, `reset`, `up`, `cfg` (settings version), `can` ([below](#what-each-side-understands)), `h` ([health](#health)) | On connecting |
| `beat` | `at`, `s` ([snapshot](#snapshot)), `h` | Every 15 min |
| `snap` | The same | Every 5 s while `live`. Whenever a [press](#presses) moves on too, then with `keep`: the server saves that one at once |
| `hist` | `rows` ([history](#history-row)), up to 50 | What the server lacks, then each new minute |
| `histReq` | `after`, `before` (Unix minutes), `max` | Once per start, to get older history back |
| `day` | [The 24-hour graphs, today's lows and highs](#day) | When they change, about once a minute |
| `log` | `lines`: `[id, at, level, text]` | As they happen, or when back online |
| `problems` | `changes`: `id`, `episode`, `type`, `key`, `title`, `tap`, `level`, `text`, `at`, `late` | From a hub without `problemsNow`: as they happen, or when back online |
| `problemsNow` | In place of `problems`, from a hub that `can`. `on`, every problem that's on: `id`, `key`, `title`, `tap`, `level`, `text`, `since`, `reminded` (how often), `late`. `over`, those that ended since the server last had the list: `id`, `text`. `happened`, what was over at once, such as a crash: as `on`, with `at` | After `welcome`, and when one starts, ends or reminds |
| `problemKinds` | `kinds`: the notification catalogue | Once per connection |
| `told` | `items`: `install`, and the problem's `id`, or its `episode` in this start of the hub | Phones that already showed a problem over Bluetooth |
| `notifyTest` | Nothing | The test button on the hub's screen |
| `settings` | `v` and every [setting](#settings) | After `welcome`, and on any change |
| `clock` | `mine`: any number, its own clock | To learn the server's |

`boot` matters because log ids, problem ids and episodes start again at each start of the hub. The `id` in `problemsNow` is
`<boot>.<episode>`, from the start the problem began in, and stays the same through restarts.

A problem the server has as on that's in neither `on` nor `over` is over too, as "<title>: back to normal".

### What each side understands

`can`, in `hello` and `welcome`, lists what a side understands beyond the first version of these messages. Missing means none of it.

**A field named like one the apps read at the top of any message must be the same type.** They read `at` as a number, so a message with another kind
of `at` is dropped whole.

| `can` | It understands |
|---|---|
| `settingsAt` | [Settings with times](#two-copies-of-the-settings) |
| `problemsNow` | `problemsNow` and `problemsHad` |
| `weather` | [Weather](#weather). In the hub's `welcome` over Bluetooth |

### Two copies of the settings

| Field | Meaning |
|---|---|
| `times` | When each setting was last changed, Unix seconds. A switch is `notify/<key>`. 0: changed on the hub when it didn't know the time |
| `timesV` | The `v` that `times` belongs to. If it differs, a version that keeps no times has changed something since, and `times` can't be trusted |

The hub owns the settings, but they can be changed through the server while the hub is offline. When a hub that keeps the times (`settingsAt`)
connects, it sends its copy and the server combines the two:

- **For each setting, the later change stands.** On a tie, or a time of 0, the hub's.
- **If `timesV` isn't `v` in either,** the higher `v` wins whole, once. It then has times.
- **An edit is always dated later than what it replaces,** even if the clocks differ.
- If the result isn't what the hub sent, the hub gets it.

With a hub that doesn't, the higher `v` always wins whole, and it isn't sent `times` or `timesV`.

A `notify` map in an edit replaces the whole map, but only the switches that differ count as changed. `notifySet` (`{"heater-co": false}`) changes
only the switches it names.

Both sides' tests read the examples in `firmware/test/fixtures/settings.json`.

## Server to hub

| `t` | Carries | When |
|---|---|---|
| `welcome` | `histUpTo`, `logsUpTo`, `problemsUpTo` (what it already has), `cfg`, `can` | Answers `hello` |
| `problemsHad` | `ids`: the `over` and `happened` it has, so the hub can forget them | Answers `problemsNow` |
| `live` | `on` | Someone started or stopped watching |
| `cmd` | `id`, `made`, and `heater` or `fan`, exactly as the app sent it | A command |
| `clock` | `mine` as it was sent, and `now`, Unix ms | Answers the hub's |
| `settings` | `v` and the settings | An edit made through the server, or a [combined copy](#two-copies-of-the-settings) the hub doesn't have |
| `history` | `rows`, `more` | Answers `histReq` |

## Server to phone

| `t` | Carries |
|---|---|
| `state` | On connecting: `snapshot`, `at`, `lastSeen`, `hubOnline`, `health`, and by the server's clock, in ms: `now`, `heardMs` (how long ago the hub was last heard; null: never), `askedMs` (how long it's been asked to speak every few seconds; null: it isn't being asked, or isn't connected) |
| `snap` | Each `beat` or `snap` from the hub |
| `hub` | `online`, `lastSeen`, when the hub comes or goes |
| `refused` | A press the server can't pass on, so it never happens: `id`, and `why` (`van-offline`, then with `lastSeen`, or `late`) |
| `day`, `settings`, `problemKinds` | The hub's latest, on connecting and when they change |
| `clock` | Answers the phone's: `mine` as it was sent, and `now`, the server's clock in Unix ms |

The phone sends `cmd`, and can send `clock` (`mine`: any number, its own clock).

### Here, lost, not known

`hubOnline` is only a socket being open, which says nothing about the other end. Whether the hub is there shows in `heardMs` beside `askedMs`: a hub
that's been asked for a while and hasn't spoken is gone. After the server's object has slept, `heardMs` can be up to a minute too
long, and `askedMs` counts from when it woke, so a hub that speaks is never taken for gone.

The apps say it of each way, Bluetooth and the server (`HubSession` in JunoKit):

| | When |
|---|---|
| **Here** | There's a way, and the hub was heard under 12 s ago: two of its snapshots missed, and a little over |
| **Lost** | There's no way. Or it's been asked to speak for that long, and hasn't |
| **Not known** | Anything else: only just opened, or only just asked |

A press is sent unless the hub is lost.

### A press's time

`made`, in a `cmd`, is when the press was made, by the clock of whoever checks it: through the server that's the server's, in Unix ms, and over
Bluetooth the hub's uptime in ms, from `prove`. Made over 5 s before it arrives, or over 5 s ahead, it's refused with `late`, so a press held
up on the way never runs later. The hub checks as well, when it takes the press from its queue.

−, + and the watch's crown wait a moment for another tap, and count as made at the last one. Leaving the app sends what's waiting at once. If
the app was suspended first and it's over 5 s old by then, the app refuses it itself, as `late`.

An app learns the server's clock from `now` in `/snapshot`, and asks for that first if it has to. A press that can't be sent within 5 s fails, and
was never sent. The hub asks for the clock after `welcome` and each hour. A `cmd` without `made` is
never late.

### Presses

How each press went is in the snapshot, for everyone: `presses`, the last 12 for the heater and the fan. Whoever made one finds it there by its `id`.

| Field | Meaning |
|---|---|
| `list` | `id` (the first 12 letters and digits of the press's, in lower case), `dev` (`heater` or `fan`), `st`, and `why` if it's `failed` or `refused` |
| `up` | The hub's uptime when this was written, ms |
| `at` | The same moment by the server's clock, Unix ms. Missing until the hub knows it |
| `from` | How far back the list goes, in uptime: a press made after it is in the list, if it arrived. 0 is the hub's start |

| `st` | It |
|---|---|
| `working` | Is being carried out. Never dropped from the list |
| `done` | Is what the device now does |
| `failed` | Didn't take (`no change`), or the device couldn't be reached |
| `overtaken` | Was replaced by later presses before it was done |
| `refused` | Was never tried: `late`, `bad command`, `nothing to do`, or no way to the device |

`want`, in the snapshot's `heater`, is what's asked of it and not there yet: `on`, `thermo`, `set`, `gear`. Missing: nothing.

**An app shows its own press** over what the hub says until the list has it (JunoKit `Presses`). One that isn't there has failed only if the list
was written after the press's 5 s were up and goes back past it: it never arrived, and can't any more. Both times are taken to the app's own
clock, with 3 s allowed for error. Anything less certain isn't called a failure. After 20 s the app stops waiting and shows what the hub says.

**When a press moves on** the hub sends everyone a snapshot at once, through the server with `keep`.

## Over Bluetooth

The hub advertises one service as "Juno Hub", and takes two apps at a time.

| | UUID | Use |
|---|---|---|
| Service | `7b2d0001-0e1d-4586-9787-30944a426a07` | What the apps search for |
| `rx` | `7b2d0002-0e1d-4586-9787-30944a426a07` | App to hub, written |
| `tx` | `7b2d0003-0e1d-4586-9787-30944a426a07` | Hub to app, notified |
| `glance` | `7b2d0004-0e1d-4586-9787-30944a426a07` | A 34-byte summary, readable without signing in |

| App to hub | Carries |
|---|---|
| `hello` | `n` (32 random hex digits), `client` (`phone` or `watch`), `app` (version), `install` (the phone's push registration). [Signing in](#signing-in) must come first: anything else is refused until then |
| `proof` | `mac`: the app has the key |
| `live` | `on`: snapshots or not. Off in the background |
| `cmd` | As through the server |
| `settings` | The fields to change |
| `told` | This phone showed that problem itself: its `episode`, and its `id` (`<boot>.<episode>`) |
| `leveling` | [Leveling](#leveling), on the phone: `on`, `id`, `resume` |
| `weather` | [Weather](#weather), from the phone: `from`, `got`, `cloud`, `sun`, `past` |

The hub sends `prove`, `welcome` (`fw`, `boot`, `cfg`, [`can`](#what-each-side-understands), [`weatherGot`, `weatherSince`](#weather)), `snap`, `day`, `settings`, `problemKinds` and `leveling`, and `problems` (with `boot`) to the
phone while the server is out of reach.

### Signing in

The app and the hub share `BLUETOOTH_KEY`, 32 random bytes, and never send it: each proves it has it. So what's overheard beside the van opens nothing,
there or on the server. It isn't encryption: someone nearby can still read what's shown.

| | Is |
|---|---|
| `hello` | As above |
| `prove` | JSON with the hub's own `n`, `up` (its uptime, ms) and `boot`, then 32 bytes: the hub's proof |
| The transcript | SHA-256 of `hello` and of `prove` without its proof, as sent, each with its length in front (4 bytes, little-endian) |
| The hub's proof | HMAC-SHA256 with the key, of `juno hub 1` and the transcript |
| `mac` in `proof` | The same of `juno app 1` and the transcript, in hex |
| The key for the seals | The same of `juno seal 1` and the transcript: for this sign-in only |

A side whose proof is wrong is disconnected at once. The app trusts nothing in `prove` until it has checked it. Over 5 s from `hello` to `prove` is too
slow to tell the hub's clock by, so it connects afresh.

**Everything the app sends after `proof` is sealed:** the byte 1, a count (4 bytes, little-endian, always higher than the last), the first 16 bytes
of an HMAC-SHA256 with the seal key of `app`, the count and the JSON, then the JSON. The hub ignores a message with a wrong seal
or an old count. What the hub sends isn't sealed.

There's no other way in: a `hello` without `n` is disconnected.

Every side's tests read the examples in `firmware/test/fixtures/sign-in.json`.

### On the radio

**Framing.** A message is cut into chunks, each with 3 bytes in front: message number (wraps at 255), chunk index, chunk count.
A new message number drops an unfinished one. Written in `firmware/lib/core/src/framing.h`, JunoKit and the Go probe.

**The order.** Each app has a queue of its own (`firmware/lib/core/src/outbox.h`): `prove` or `welcome`, `leveling`, `problems`, `snap`,
`settings`, `day`, `problemKinds`. The last four are written when their turn comes, so a slow phone gets the newest once, not each one it
missed. A message that has begun is finished first. An app that takes nothing for 10 s is disconnected.

**Refused.** Out of buffers, the hub refuses a write and never sees the message. The app (`HubWrites` in JunoKit) then fails a command at
once and never repeats it. It says `hello`, `live` (as wanted by then) and `told` again after a second, up to 3 times. Not signed in 20 s after
connecting, it connects afresh.

### Leveling

For the phone's Live Activity, in CarPlay and on its Lock Screen. Over Bluetooth only. The app asks with `on` and an `id` it makes for each start;
`resume` picks up after a lost connection. The hub answers at once, then with each tilt reading, about once a second, until it's over:

| Field | Meaning |
|---|---|
| `id` | Which session this is about. The app ignores any but its own: an old one's last messages may still be on their way |
| `on` | False: it's over, and `why`: `level` (for 2 min), `time` (30 min is the most), `stopped` or `unknown` (the hub has restarted since). Nothing else is sent then |
| `head`, `ends` | `word` and `value` as on the hub's Level page ("Head up", "0.9°"; no value when level). "Not set": the hub was never told what level is. "–": no reading. `level`: level that way |
| `blocks` | How many high under each tire: driver front, driver rear, passenger front, passenger rear |
| `freshS` | How long the reading counts as current |

- `resume` never starts leveling, so a connection coming back can't.
- At each sign-in the phone says how things stand: `resume`, or `on: false` without an `id`. A stop made out of range gets through that way.
- An older hub doesn't answer. With no answer in 5 s the app gives up and takes the start back.

Every side's tests read the examples from `firmware/test/fixtures/leveling.json`.

### Weather

The next 10 days' sun, from the iPhone to the hub, to work out when the battery will run out. The hub usually has no internet and doesn't know where it is; the
phone beside it has both. What the hub does with it: [`HUB.md`](HUB.md#when-the-battery-runs-out).

```mermaid
sequenceDiagram
  participant A as Apple
  participant P as iPhone, Juno open
  participant H as Hub
  P->>H: signs in over Bluetooth
  H->>P: welcome: can weather, weatherGot
  alt the hub's is under 3 h old
    P->>P: nothing to do
  else older, or none
    P->>A: the hours ahead, for an approximate place
    A->>P: each hour's cloud
    Note over P: adds the sun's height, leaves out the place
    P->>H: weather, sealed, once no press is on its way
    H->>H: checks it, and uses it from now on
    H->>H: saves it to flash, once no press is under way
  end
```

| Field | Is |
|---|---|
| `from` | When the first hour starts, Unix seconds |
| `got` | When Apple gave it, Unix seconds, by the phone's clock |
| `cloud` | One number an hour, 0 to 100 %. At most 240 hours; fewer is fine |
| `sun` | As many: the sine of the sun's height × 100, averaged over the hour. 0 at night |
| `past` | `true`: these are days gone by, not the forecast. Missing otherwise |

`weatherGot` in `welcome` is the `got` of the one the hub has; missing if it has none. `weatherSince`, Unix seconds, asks for the days gone by from then until now, which the hub measures the panels by;
missing once it has them. The phone sends them after the forecast, as a second `weather`. It sends them each time the hub asks at sign-in. If Apple has none it tries again after 3 h, and the hub does without meanwhile.

- **When.** Only with Juno on screen and signed in over Bluetooth, and only if the hub's is 3 h old. The hub says how old its is, so two phones don't both ask, and
  one that has lost it gets another at once. After a failure the phone waits 15 min. One the hub didn't get is sent again without asking Apple again.
- **A press goes first,** on both sides. A message is about 1.5 KB, in 4 writes.
- **Refused whole** if the two lists differ in length, a value is outside 0 to 100, there are none or over 240 hours, or a time is missing. The hub logs why and keeps the one it has.
- **The place never leaves the phone,** except to Apple. The sun's height by the hour gives a place away too, so it goes over Bluetooth only, and the hub keeps it out of every
  log, snapshot, history row and message to the server (`scripts/rules`). Someone near enough to overhear it is beside the van already.
- **Older ones.** An older hub doesn't say it `can`, and gets none. An older phone sends none.

The message is made in JunoKit (`WeatherMessage`; `WeatherAsk` says when) and read in `firmware/lib/core/src/forecast.h`. Both sides' tests read `firmware/test/fixtures/insights.json`.

### Glance

For the watch's complication and the iPhone's widget. Little-endian; an age of `0xFFFF` means unknown.

| Offset | Size | Field | Unit |
|---|---|---|---|
| 0 | 1 | Layout version | 1 |
| 1 | 4 | Time | Unix seconds |
| 5 | 1 | Battery | % |
| 6 | 2 | Battery voltage | V × 100 |
| 8 | 2 | Battery current, signed, + charging | A × 10 |
| 10 | 2 | Battery age | s |
| 12 | 1 | Heater state | Velit's number |
| 13 | 1 | Heater flags | Bit 0 on, bit 1 thermostat, bit 2 °F |
| 14 | 1 | Heater set temperature | Heater's unit |
| 15 | 1 | Room temperature, signed | Heater's unit; -128 unknown |
| 16 | 2 | Heater age | s |
| 18 | 2 | Fridge, signed | °F × 10 |
| 20 | 2 | Fridge age | s |
| 22 | 1 | Propane | % |
| 23 | 2 | Propane age | s |
| 25 | 2 | Solar | W |
| 27 | 2 | Solar age | s |
| 29 | 1 | Battery level | 1 good, 2 low, 3 critical; 0 unknown |
| 30 | 1 | Hub flags | Bit 0 server connected, bit 1 watching |
| 31 | 1 | Fan flags | Bit 0 on: anything but Off, so its lid open too. Bit 1 still getting there |
| 32 | 2 | Fan age | s |

Hubs before the fan was added send only the first 31 bytes.

## Snapshot

One object per device, missing until the hub has heard it. The apps show the hub's words and levels as they are.

**On most cards:** `age` (seconds since heard; null: never), `freshS` (how long it stays fresh: older is shown as old),
`level` (`good`, `low`, `critical`), and `warn` (a fault the device reports, in the hub's words; missing when there's none).

| Card | Fields |
|---|---|
| `battery` | `soc` %, `v`, `a` (+ charging), `ah` left, `cap` Ah, `tC`, `cells` mV, `fault`, `cycles`, `health` %, `usedWh` used since midnight by everything in the van, measured for `usedMin` minutes of it (both missing until the hub knows the time), `level`, `warn`, `eta` at the present current (`k`: `full`, `steady`, `toFull`, `toEmpty`; `h` hours), `runsOut` ([below](#when-it-runs-out)) |
| `solar` | `w`, `state`, `yieldWh` collected since midnight (missing until the hub knows the time), `v`, `a`, `err`, `loadA`, `warn` |
| `heater` | `state`, `on`, `thermo`, `set`, `f` (true: °F), `setLo` and `setHi` (where holding − or + stops), `gear`, `fault`, `room`, `v`, `alt` m, `warn` |
| `propane` | `pct`, `lb` left, `level`, `mm` (trusted readings only) and its `mmAge`, `q` quality, `tC`, `batV`, `tx`, `ty`, `id` |
| `fridge` | `f` °F, `state` (`cold`, `warm`, `freezing`), `lo` and `hi` since midnight (`f`, `agoS`), `rh` %, `bat` % |
| `starlink` | `state` (`online`, `obstructed`, `noSignal`, `offline`, `accountIssue`), `latencyMs`, `upFraction`, `dishUptimeS`, `obstructedFraction`, `packetLoss`, `downlinkBps`, `powerNowW`, `powerAvgW`, `powerMinW`, `powerMaxW`, `dropouts` (`cause`, `count`, `seconds`), `alert`, `warn`. Shown to people as Space Beam |
| `usage` | Space Beam's data this billing month, by Starlink's count: `gb`, `limitGB` (missing: no limit), `pct` of it, `from` and `to` ("Dec 4", "Jan 4"), `ended` (true: Starlink no longer takes the hub's sign-in). With no figure yet, only `ended` and a null `age` |
| `fan` | `mode` (`off`, `vent`, `auto`, `manual`), `running` (false in Auto: standby), `speed` 0–10, `lidOpen`, `airOut`, `set` °F, `timerS` left, `timerSteps` min, `w`, `busy` (still getting there), `resyncing`, `note` (why the last request didn't happen) |
| `air` | `co2` ppm, `word` ("Fresh" to "Bad"), `level`, `tC` (warmed by the board), `rh` % |
| `tilt` | `x`, `y`, `z`: gravity in g, on the board's axes |

### When it runs out

`battery.runsOut`, [worked out by the hub](HUB.md#when-the-battery-runs-out) once a minute. Missing: it can't say, or the hub is from before it, and screens show a dash.

| Field | What it is |
|---|---|
| `k` | `never`: not in the next 10 days, shown as ∞. `at`: at a time |
| `at`, `text` | With `at` only: Unix seconds, and the words every screen shows: "Thu 3 AM", or "Jan 8" from 6 days on. In the van's timezone |
| `to` | The % it counts down to: 10, or 0 once it's at 10 |
| `level` | `good`; `low` at 72 h or less; `critical` at 24 h or less |
| `forecastAge` | s, only once the weather it rests on is 24 h old |

### Health

Sent beside the snapshot as `h`.

| Field | Meaning |
|---|---|
| `build` | The first 8 characters of its build's name in `firmware/builds` |
| `fw`, `up`, `reset` | Version, uptime in seconds, why it last restarted |
| `heapKB`, `heapLowKB`, `psramKB` | Free internal RAM now and at its lowest, and free PSRAM |
| `chipC` | The chip's temperature |
| `history` | Minutes held |
| `wifi`, `rssi` | Wi-Fi signal, and each device's Bluetooth signal at the hub |
| `confirmed` | False while a new version is still proving itself |
| `bench` | True on the bench build |

### Day

`bucketMin`, then `battery`, `inside`, `solar`, `fridge`, `air` and `fan`: each with `p`, the last 24 hours (48 half-hour points, oldest
first, null for unknown), and `lo` and `hi`, since midnight. `from` and `to` are that day's start and end, Unix seconds, so an app that
hasn't heard the hub since can name the day. `solar` also has `today`: `p`, today's watts from 5 AM to 9 PM (32 half hours by the van's clock, null
where there's no reading or it's still to come, so all of it just after midnight), and `top`, the watts at the graph's full height: the most in the hub's 7 days, at least
50. Until the hub knows the time there's no `from`, `to`, `lo`, `hi` or `today`. Then `usage`, if it's known: `days` (GB, each day of the billing month so far), `start` (when
the first one began, Unix seconds: midnight UTC, as Starlink counts days), `length` (days in the month) and `hi` (the most in a day).

### History row

One array a minute, in this order. Null is unknown. New values go on the end, so older rows are shorter.

| # | Value | Unit |
|---|---|---|
| 0 | Minute | Unix seconds ÷ 60 |
| 1 | Battery | % |
| 2 | Battery voltage | V × 100 |
| 3 | Battery current | A × 10 |
| 4 | Solar | W |
| 5 | Solar today | Wh ÷ 10 |
| 6 | Fridge | °F × 10 |
| 7 | Propane | mm |
| 8 | Room | Heater's unit |
| 9 | Heater state | Velit's number |
| 10 | Heater flags | Bit 0 thermostat, bit 1 on |
| 11 | Dish state | In the snapshot's order, from 0 |
| 12 | Dish latency | ms |
| 13 | CO₂ | ppm |
| 14 | Fan speed | 0–10 |
| 15 | Fan mode | 0 off, 1 vent, 2 auto, 3 manual |
| 16 | Used by everything in the van | W. A little below 0 now and then ([`HUB.md`](HUB.md#history)) |
| 17 | Solar charger's state | Victron's number: 0 off, 3 bulk, 4 absorption, 5 float |
| 18 | Space Beam's watts | W × 10, an average ([`HUB.md`](HUB.md#history)) |
| 19 | The fan's watts | W × 10, approximate ([`DEVICES.md`](DEVICES.md#maxxfan-and-its-board)) |

## Settings

| Field | Meaning |
|---|---|
| `v` | The version: one higher after each edit |
| `propaneSensor` | Which Mopeka sensor is the tank (6 hex digits) |
| `propaneFullMM` | The level of a full tank |
| `level` | The tilt reading when the van was level: `[x, y, z]` |
| `keep` | Keep history, log and clock through a restart (true unless set) |
| `screenSleepMin` | Minutes until the screen goes dark (2 unless set; 0: never) |
| `tz` | POSIX time zone |
| `notify` | Notification key to false, for those switched off |

Unknown fields are kept. The times of the changes, and what happens when both sides made some: [above](#two-copies-of-the-settings).

## Commands

A `cmd` has an `id` and one of these objects. Any combination of fields works. The heater's are applied in the order shown.

| `heater` | Meaning |
|---|---|
| `on` | Start (in the mode `thermostat` says, or thermostat) or stop |
| `thermostat` | Without `on`: thermostat or manual |
| `temp` | Set temperature, in the heater's unit |
| `gear` | 1–5, in manual |

| `fan` | Meaning |
|---|---|
| `mode` | `off`, `vent`, `auto`, `manual` |
| `speed` | 1–10. Starts Manual from Off or Vent |
| `airOut` | Air out, or in |
| `lidOpen` | In Manual |
| `set` | What Auto aims for, °F |
| `timer` | Minutes, in Manual. 0 cancels it |
| `resync` | True: take the fan through its known points |

Every side's tests read the fan's examples from `firmware/test/fixtures/fan.json`.

| Why a press didn't happen | Said by | Meaning |
|---|---|---|
| `heater-not-responding`, `fan-not-responding` | The hub's list | No answer over Bluetooth |
| `no change` | The hub's list | The device was asked, and didn't do it |
| `bad command` | The hub's list | It couldn't be read, so none of it was done |
| `nothing to do` | The hub's list | No field it knows |
| `late` | The hub's list, the server's `refused`, or the app | It took too long to arrive, so it wasn't done ([a press's time](#a-presss-time)) |
| `van-offline` | The server's `refused`, or the app | The hub isn't connected |
| `no-connection` | The app | No way to the hub or the server, so it wasn't sent |
| `hub-busy` | The app | The hub refused the write, so it never had the command |

## The van

The locks and engine. The server works them through Ram's cloud (`server/src/ram.ts`), so the hub has no part in it, and this is the
same whichever way the app reaches the hub. Ram doesn't say whether this van is locked, so nothing here does.

`POST /van`:

| Field | Meaning |
|---|---|
| `id` | Made by the app for each tap. The same one again is never sent to Ram twice: it gets that press's answer |
| `do` | `lock`, `unlock`, `start`, `stop` |
| `at` | When it was tapped, Unix **milliseconds**, by the server's clock: the app corrects its own by `now` |
| `from` | `phone` or `watch`, and the first 8 characters of its install id; `siri 3fa9c1d2` for one Siri made on that phone. For the logs |
| `tell` | An install id, as in `POST /devices`: if the press doesn't work, that phone gets [a notification](NOTIFICATIONS.md#a-press-siri-made). Siri's have it. Missing for a tap |

The answer is two lines of JSON: `vanTaken` (`id`) at once, then `vanAck` (`id`, `ok`, `van`) when it's settled, within 90 s. A press that's settled
already gets only the second. If the app leaves, the press goes on: it asks `GET /van?id=` later.

| Field of `van` | Meaning |
|---|---|
| `now` | The server's clock, Unix milliseconds |
| `until` | When a remote start from Juno ends, Unix seconds: 15 min after Ram confirmed it. Missing when there's none. If someone stops the engine at the van, nobody tells the server |
| `last` | The press asked about: `id`, `do`, `at`, `state` (`pending`, `done`, `failed`, `no-answer`), `why`, `words`. Missing if the server never had it |

**`failed` means it didn't happen.** If that isn't certain it's `no-answer`: Ram may have it, and nobody can take it back.

| `why` | `words` | Meaning |
|---|---|---|
| `late` | Too late | Tapped over 5 s before it arrived, or by a clock that far ahead. Not sent |
| `ram-down` | Ram is down | No sign-in to Ram within 20 s. Not sent |
| `ram-sign-in` | Ram sign-in | Ram refused the email, password or PIN, or they aren't set. Not sent |
| `refused` | The van refused | Ram or the van said no |

Presses go to Ram in the order they arrived: each waits until Ram has taken the one before.
