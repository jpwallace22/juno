# Architecture

How Juno is put together, and why: its parts, who owns which data, how things move between them, and where something new belongs.
The [README](../README.md#how-it-fits-together) has the picture of the whole system.

The details are elsewhere: the hub's insides in [`HUB.md`](HUB.md), every message in [`MESSAGES.md`](MESSAGES.md), notifications in
[`NOTIFICATIONS.md`](NOTIFICATIONS.md), the devices in [`DEVICES.md`](DEVICES.md), the look in [`DESIGN.md`](DESIGN.md).

## What shapes it

| Fact | So |
|---|---|
| The van is usually offline | The hub works alone. Everything else catches up later |
| The devices are old-fashioned: one connection at a time, no accounts, some only broadcast | One thing in the van talks to them, and everyone asks it |
| Heater, fan, locks and engine are real, and can hurt | A press works now or fails now. Never late, never twice |
| One van, one household | One server object, no accounts, no brokers. Cloudflare's free plan |
| It's run by one person | Few parts, plain protocols, logs from everywhere in one place |

## The parts

| Part | Owns | Never |
|---|---|---|
| **Hub** (`firmware/`) | The devices, what a reading means, settings, history, problems and their words | Waits for the internet to do something in the van |
| **Fan's board** (`fan-board/`) | Nothing. Presses buttons, reports what it measures | Decides, or remembers a state |
| **Server** (`server/`) | Phones to notify, who's been told, long history, the van's locks and engine | Interprets a reading, changes a command, or keeps one for later |
| **iPhone and watch** (`Juno/`, `Watch/`, `JunoKit/`) | A tap, until it's answered | Work out or keep hub data |
| **Widgets, complication** (`PhoneWidgets/`, `WatchWidgets/`) | The last thing they drew, since iOS draws them without the app | The same |
| **Mac tools** (`scripts/`) | Nothing | Are needed for the van to work |

**The one exception to "the hub is the source":** the locks and engine. They're worked through Ram's cloud, which needs the internet, and the hub usually has none.

### Inside each part

Each keeps its decisions apart from its hardware and network, so they can be tested on a Mac.

| Part | Decisions, tested alone | Hardware and network |
|---|---|---|
| Hub | `firmware/lib/core`; decoders in `firmware/lib/juno`; messages shared with the fan's board in `firmware/lib/fanlink` | `firmware/src` |
| Fan's board | `fan-board/lib` | `fan-board/src` |
| Server | `server/src/lock.ts` | `server/src/van.ts` (the object, its tables, sockets), `server/src/ram.ts`, `server/src/push.ts`, and the modules below |
| Apps | `JunoKit` | `Juno/HubBLE.swift`, `Juno/RemoteVan.swift`, `Juno/ServerRoute.swift`, `Watch/WatchHub.swift`, `Juno/VanLink.swift` |

- `server/src/index.ts` only checks the token and hands on to the one Durable Object. What the object does is in a module for each of the
  server's roles. Each gets the storage, the clock and the ways to send (`server/src/parts.ts`):

  | Module | Has |
  |---|---|
  | `server/src/sessions.ts` | The hub's and apps' connections: which socket is the hub's, when it was last heard, asking it to speak |
  | `server/src/copies.ts` | Copies of the hub's data: snapshot, history, health, everyone's logs |
  | `server/src/settings.ts` | The copy of the settings, and edits made through the server |
  | `server/src/delivery.ts` | Notifications: phones, badges, who's been told |
  | `server/src/presses.ts` | The locks and engine |

- `Juno/Van.swift`, `Juno/HubBLE.swift` and `Juno/ServerRoute.swift` are the same code on the phone and the watch.
- The hub's own screen is a client too: it draws from the hub's state, and its taps are commands.

## Who owns which data

Every piece has one owner. Others may keep a copy to show, never to decide by.

| Data | Owner | Kept in | Copies |
|---|---|---|---|
| Readings, and what they mean | Hub | Memory (`hub::state`) | The server's latest snapshot (`kv`). The apps while open. The widget's and complication's last |
| Settings | Hub | Flash | `kv` on the server, where they can be edited too ([below](#settings)) |
| History, 7 days | Hub | Memory that survives a restart, not a power cut | `history` on the server |
| History, 8 to 100 days | Server | `history` | None |
| 24-hour graphs, today's solar graph, lows, highs and solar total, the notification catalogue | Hub | Worked out | `kv` |
| What's wrong now | Hub | Flash, when it changes | `problems` |
| Who's been told, and what's still to be sent | Server | `deliveries`, until 30 days after the problem | None |
| Phones and badges | Server | `devices` | None |
| Lock and engine presses | Server | `van`, for 14 days | The app that pressed |
| Log lines | Whoever wrote them | Hub: memory that survives a restart. Apps: a file | `logs`, for 100 days |
| Hub health | Hub | Memory | `health`, a sample every 5 min for 100 days |
| The fan's state, timer and calibration | Hub | Memory, and flash for what a power cut would lose | The snapshot |
| Starlink's sign-in | Hub | A flash partition of its own | None. Never in a message or a log |
| The coming days' weather | Hub | Memory, and flash when a new one comes. It runs out after 10 days | None. Never in a snapshot, a log or the server: it gives away where the van is |
| When the battery runs out, and what's learned for it | Hub | Memory; what's learned, in flash once an hour | The answer: the snapshot. What's learned: none, it's learned again from new hours |
| Ram's sign-in | Server | Cloudflare's secrets | None |

`kv` holds single values by name. The names in the server's column are its tables, made in `server/src/van.ts`.

## How things move

### A reading

```mermaid
flowchart LR
  D[Device] -->|"broadcast or connection"| DEC[Decoder] --> ST[("hub::state")]
  ST --> MEAN["What it means (lib/core)"]
  MEAN --> SCR[Hub's screen]
  MEAN --> SNAP[Snapshot]
  SNAP -->|Bluetooth| APP[Apps]
  SNAP -->|WebSocket| SRV[Server] --> APP
```

- **A snapshot is the whole state,** each reading with its age and how long it stays fresh. One that's lost is put right by the next, so nothing is ever resent.
- **Every 5 s while someone watches,** else every 15 min to the server. Watching also decides how often the devices are read ([`HUB.md`](HUB.md#watching-and-idle)).

### A command to the heater or fan

```mermaid
sequenceDiagram
  participant A as App
  participant S as Server
  participant H as Hub
  participant D as Heater or fan
  Note over A: Shows it at once
  alt Bluetooth is up
    A->>H: cmd
  else
    A->>S: cmd
    S->>H: cmd, untouched
  end
  H->>D: Carries it out
  H-->>A: snapshot: how the press went
  Note over A: Keeps it, or takes it back and says why
```

- **It asks for a state** ("Manual, speed 6"), never a button.
- **One way only, never both** (`HubSession` in JunoKit).
- **If the hub isn't connected** the server says so at once. It doesn't keep the command.
- **How it went** is on the hub's list of presses, in a snapshot sent to everyone at once each time one moves on.
- **Its `id` is in every log line about it,** on every side.

### The locks and engine

The app asks the server, whichever way it reaches the hub. The server saves the press, sends it to Ram once, and says how it went. If nobody can tell, it says that.
More in [`MESSAGES.md`](MESSAGES.md#the-van).

### Siri

Siri AI (iOS 27.3) is given the whole van, and works out herself what to use:

| | Where | What it is |
|---|---|---|
| The skill | `Juno/Skills.skillsbundle` | What Juno is and how the van works, in plain English. She reads it when a request is about the van |
| The tools | `Juno/SiriTools.swift` | What she can read (now, and the last 30 days) and do (engine, locks, fan, heater). She picks by their descriptions |
| What they run | `Juno/SiriVan.swift` | The same `HubLink` and `VanLink` as the screens, with Juno in the background |

- **She reasons, the hub decides.** She gets the hub's numbers, words and levels as they are, each with its time and whether it's old. A new figure for her is worked out on the hub.
- **Nothing is asked first, and nothing is silent.** A tool returns what came of it. The fan's and heater's also return how it was before, so "cancel" can put it back, and how it is after: the hub leaves out what a mode doesn't have, and
  still says "done".
- **The engine and locks** return once the server has the press, since Ram can take 90 s. If it fails after that, the server tells the phone that asked ([`NOTIFICATIONS.md`](NOTIFICATIONS.md#a-press-siri-made)).
- **History** comes from the server, so it needs the internet. Propane and Space Beam aren't in it.

### Settings

Changed on the hub's screen or console, or by an app over Bluetooth, the hub saves them, raises their version and sends them to everyone. Changed through the server, the server
raises the version of its copy and sends that on, or keeps it until the hub is back. Then the two copies are combined: for each setting the later change stands
([`MESSAGES.md`](MESSAGES.md#two-copies-of-the-settings)).

### The weather

```mermaid
flowchart LR
  AP[Apple Weather] -->|each hour's cloud| PH["iPhone, open beside the van<br/>adds the sun's height"]
  PH -->|"Bluetooth, sealed"| HU["Hub<br/>memory and flash"]
```

The iPhone brings it because it knows where the van is, and the hub usually has no internet. The hub says how old its own is, so the phone asks Apple only when that's 3 h. It goes no further than the hub, which works out [when the battery runs out](HUB.md#when-the-battery-runs-out) from it.
Fields, limits and failures: [`MESSAGES.md`](MESSAGES.md#weather). How the hub keeps it: [`HUB.md`](HUB.md#weather).

### A notification

The hub decides something is wrong and words it. The server sends it to every phone once. If an engine or lock press of Siri's fails, the server decides and words it, for the phone that asked. With no internet, the hub gives it to a phone in range over Bluetooth, which shows it itself.
More in [`NOTIFICATIONS.md`](NOTIFICATIONS.md#how-one-gets-to-you).

### History and logs

The server says what it has up to, and the hub sends the rest. The same question works after a minute or a month offline. After a power cut it goes the other way: the hub asks the server for its
last 7 days.

## Connections

| Between | How | Opened by |
|---|---|---|
| Hub and devices | Bluetooth: broadcasts, and connections to the battery, heater and fan's board | Hub |
| Hub and Space Beam | HTTP on the van's Wi-Fi | Hub |
| Hub and server | One WebSocket | Hub. Nothing can connect in to it from the internet |
| Hub and Starlink's account service | HTTPS | Hub |
| Apps and hub | Bluetooth, two apps at a time | App |
| Phone and server | WebSocket while open, and HTTPS | App |
| Watch, widget and server | HTTPS. The watch can't use WebSockets | App |
| Server and Apple, server and Ram | HTTPS | Server |
| iPhone and Apple's weather | WeatherKit, with Juno open beside the van and at most every 3 h | App |

**Design for two iPhones and a watch.** That's one more than the hub takes over Bluetooth at once, so any of them may have to go through the server.

Which way an app takes, and when it gives one up: [`MESSAGES.md`](MESSAGES.md#bluetooth-or-the-server).

**Versions.** The parts are installed at different times, so messages are only ever added to, and each side copes with the other being older.

## What runs at the same time

- **The hub** has a main loop and a few tasks, for work that would otherwise hold up a command ([`HUB.md`](HUB.md#how-the-code-is-laid-out)). They share `hub::state` under one lock. Reaching the server
  and the dish has its own, so a press never waits for the internet. It
  has one Bluetooth radio, which makes one connection at a time, for a press before a reading.
- **The server** is one Durable Object, one event at a time. It has one alarm, set for the first of what's due (`jobs`): ending the live view,
  notifications to try again, and presses a restart cut off. Anything it waits for (Apple, Ram) lets others in, so what matters is saved first. It can be put to sleep at any moment, and
  memory doesn't survive that.
- **The apps** keep their state on the main thread.

## Keys

| Key | Held by | Opens |
|---|---|---|
| `HUB_TOKEN` | Hub, server | The hub's WebSocket |
| `BLUETOOTH_KEY` | Apps, hub | Bluetooth sign-in. Proved, never sent ([Signing in](MESSAGES.md#signing-in)) |
| `APP_TOKEN` | Apps, server | Everything on the server except the next one |
| `VAN_TOKEN` | Apps, server | The locks and engine, and reading the logs, which say when they were used |
| `FAN_SECRET` | Hub, fan's board | The fan's board |
| `OTA_PASSWORD` | Hub, the Mac | Updating the hub over the van's Wi-Fi |
| `WIFI_PASSWORD` | Hub | The van's Wi-Fi |

- **No token goes over Bluetooth,** where anyone near could hear it. The locks have one of their own, so what shows the readings doesn't open the doors.
- The glance (battery, heater, room, fan) can be read over Bluetooth without signing in. It changes nothing.
- The hub's console, on the van's Wi-Fi, has no password.
- Where each one is kept: [README, "Setup"](../README.md#setup). None is ever in the repo, a message or a log.

## When something's missing

| Missing | Still works | Doesn't |
|---|---|---|
| Internet in the van (normal) | Everything in the van. Notifications over Bluetooth, to a phone in range | Anything from away. The locks and engine, unless the phone has internet |
| Bluetooth to the hub | Everything, through the server | Leveling on the phone |
| The server | Everything in the van | From away, pushes, the locks and engine |
| The iPhone, or its weather | Everything. The hub keeps the last one until its hours run out | A newer forecast |
| The hub | The locks and engine. The last snapshot, shown as old | Readings and commands |
| The fan's board, or any device | The others. Its card gets old, and after 30 min it's a problem | That device |

## Where something new belongs

| You're adding | It goes |
|---|---|
| A device | Decoder in `firmware/lib/juno`, meaning in `firmware/lib/core`, a card in the snapshot. Nothing else talks to it |
| A value a screen needs | Worked out on the hub, in `lib/core`, and sent. Never worked out in an app |
| Something to do to a device | A `cmd`, through the same way in as the others, with an `id` and an honest failure |
| Data to keep | One owner in the table above. Say how long, and what a restart, a power cut and a month offline do to it |
| A setting | The hub's settings |
| A notification | One entry in the hub's catalogue |
| Work on the hub that waits | Its own task if it waits for the internet or a slow device, not the main loop |
| A way for the apps to reach something | The connection code there is (`HubLink`, `RemoteVan`, `ServerRoute`, `WatchHub`), not a new one |
| Something for Siri to know or do | A tool in `SiriTools.swift`, by the ways there are. The skill only if she needs it explained |
| Something that needs protecting | Ask which key opens it. A new key only if none of these fits |
| A cloud service | The server, and only if it can't be done in the van |

## Where it isn't even

Known exceptions to what's above. Don't copy them.

- **A fan tap on the hub's screen** goes to the fan directly, not through the handler the others share. The heater page's does.
- **The heater's and fan's words** are written in `lib/core` and again in JunoKit, because the apps word a tap before the hub has heard of it. `firmware/test/fixtures/device_states.json` keeps them the same.
- **The weather is a cloud service the iPhone asks, not the server.** Only the phone knows where the van is, and it can hand it over in the van with no internet there. The place isn't
  sent to the server, which would then have to keep it.
- **Sending to the hub is written more than once:** for the phone on screen, the phone in the background (the widget and Siri), and the watch.

## Why it's like this

| Decision | Instead of | Because |
|---|---|---|
| A hub in the van | The phone talking to each device | The devices take one connection each, and someone has to watch when no phone is there |
| The hub decides what a reading means | Each app deciding | Four screens would disagree |
| Whole snapshots | Sending changes | A lost message fixes itself, and there's nothing to keep in step |
| One Durable Object | A database and a service | One van. One place where everything happens in order |
| The hub connects out | Reaching in to the van | Starlink gives no address to reach, and nothing is open to the internet |
| Bluetooth to the apps, not the van's Wi-Fi | HTTP on the local network | Wi-Fi is off with Space Beam, which is most of the time |
| No queue of commands | Keeping them until the van is back | A heater that starts hours later is dangerous |
| JSON everywhere | A binary format | It's read in logs, and new fields are free. The glance is binary, as it has to fit one read |
| Messages written by hand in three languages | Generated code | Few of them, and shared examples in `firmware/test/fixtures` catch drift |
