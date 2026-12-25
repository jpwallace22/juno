# Juno

A van's control system in daily use: an ESP32 hub with a touchscreen, iPhone and watch apps, a Cloudflare server and the
roof fan's own board. `README.md` has the diagram and layout; `task` lists every command.

## Safety: the fan and heater are real

**Never run, stop or change the fan or heater, by any route, without the owner's yes for that exact action, asked right
before.** Someone may have their hands in the fan. A yes to a plan, or an earlier yes, doesn't count.

- Routes: the hub's console, `POST /cmd`, Juno with `-liveHub`, `task app:sim-remote`, the Mac probe's `fan press` / `do` / `times` and
  `hub '{…}'`,  the boards' serial consoles, taps on the hub's screen (`touch hold`).
- A hook asks before the ones it knows (`.claude/hooks`). It can't see inside scripts. If it asks, don't look for a way round.
- Before a new kind of test, show it can't reach the real hub or server.

## The rules

1. **The hub is the source.** It reads the devices, decides what a reading means and owns settings, history and thresholds.
   The apps, the server and the hub's own screens show what it says. If a client needs a derived value, the hub works it
   out and sends it. The fan's board holds no state or decisions: it presses buttons and reports.
2. **Software never limits a device.** No guards, run limits, preconditions or rate limits. Commands go straight through.
3. **No press is ever lost.** Show it at once, keep it, carry it out when the device can, whatever is under way.
4. **No unapproved UI.** Everything on a screen comes from an approved mockup or copies an existing screen exactly
   (`/new-ui`). Colours, type and spacing come from `design/tokens.json`.
5. **Screens show data only.** No advice, hints or filler. The dish is **Space Beam** wherever a person reads it; "Starlink" is
   for code and logs. The heater burns gasoline, never "diesel".
6. **Offline is normal.** The hub usually has no internet.
7. **No hacks.** Nothing that only makes something look like it works. An honest empty state is fine.

## Working here

- **A plan isn't a go.** Agreeing with a plan or asking a question isn't permission to change code. Wait for "go", and keep the
  agreed order.
- **Find the cause first** (`/diagnose`): logs, then a failing test, then the fix. Don't name a cause you haven't measured.
- **Look it up.** Manufacturer docs, reference decoders and `docs/RESEARCH.md` before guessing. Work numbers out from specs;
  don't ask the owner to run experiments. Read `docs/HUB.md` §2 before asking about hardware.
- **Test on demand.** Trigger timed behaviour from a test or a console command; don't wait it out.
- **Every failure leaves a log line:** a failed connection, a dropped or refused command, a retry given up. Never tokens or location.
- **Read the owner's edits first.** If they say they changed a file, `git diff` it before touching it.

## Before you say it's done

| Changed | Run |
|---|---|
| Anything | `task test` |
| Hub hardware code (`firmware/src`) | `task hub:update`, then check the live hub (`/hub-hardware`) |
| App or watch | Also build it: `task app:sim`, `task app:sim-watch` (demo data) |
| Server | Also `task server:check` (Node 22 or newer) |
| `scripts/` | Also `go vet ./... && go test ./...` there |

Say what you checked and what you didn't. Update the doc that describes what you changed in the same commit.

## Installing and committing

- **The owner installs the apps.** Never `deploy.sh` or `task app:deploy`; say it's ready.
- Updating the hub over Wi-Fi is fine without asking. Checks after it only read.
- Commit finished work without asking, one topic each. Don't push unless asked. This repo is public: no secrets, addresses
  or location.

## Generated: change the source, not the file

| File | Source | Command |
|---|---|---|
| `firmware/src/theme.h`, the token block in `Juno/Theme.swift` | `design/tokens.json` | `task tokens` |
| `firmware/src/fonts/` | `design/tokens.json`, `design/fonts` | `task tokens:fonts` |
| `firmware/src/pictures.cpp` | `design/pictures` | `task pictures` |
| `Juno.xcodeproj` (ignored) | `project.yml` | `xcodegen generate` |

## Docs

`HUB.md` (the system; §8 is the message contract), `DESIGN.md`, `NOTIFICATIONS.md`, `RESEARCH.md` (device protocols) and
`OBSERVABILITY-PLAN.md` describe what exists. `HUB-FIRST.md` is a finished plan: only §3 (the Bluetooth link) and §9 (the
rule and its audit) still guide work.
