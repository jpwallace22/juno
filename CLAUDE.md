# Juno

A van's control system in daily use: an ESP32 hub with a touchscreen, iPhone and watch apps, a Cloudflare server and the
roof fan's own board. `README.md` has the diagram and layout, `docs/ARCHITECTURE.md` the system design; `task` lists every command.

## Safety: the fan, the heater, the van's locks and its engine are real

**Never run, stop or change the fan or heater, lock or unlock the van, or start or stop its engine, by any route, without the owner's
yes for that exact action, asked right before.** Someone may have their hands in the fan, and the van may be parked indoors or left
unlocked with nobody near. A yes to a plan, or an earlier yes, doesn't count.

- Routes: the hub's console, `POST /cmd`, Juno with `-liveHub`, `task app:sim:real`, the Mac probe's `fan press` / `do` / `times` and
  `hub '{…}'`,  the boards' serial consoles, taps on the hub's screen (`touch hold`). The locks and engine: anything that signs in to Ram's cloud.
- The consoles are free to use for everything else. A hook (`.claude/hooks`) asks only when a command plainly moves the fan or
  heater, or could work the locks or engine. It misses plenty, so its silence isn't permission. If it asks, don't look for a way round.
- Before a new kind of test, show it can't reach the real hub or server.

## What done means

**The whole thing is good, not only the part that was asked about or is easy to see.** Work out what good means for this piece of work on every line
here before designing it, choose the design by the answers, and prove each one at the end.

| | What you have to be able to answer |
|---|---|
| **Works** | Does it do the job in real use, with old data, no data, offline and after a restart? |
| **Performs** | How fast does it need to be, and how fast is it on the real device? |
| **Resources** | What does it cost in memory, battery, data and storage, and how much is left? |
| **Scales** | What happens with ten more of these, or a year more data? |
| **Composable** | Is it one piece that others can use, or a one-off? |
| **Observable** | If it goes wrong in the van, do the logs show it without the owner having to say? |
| **Maintainable** | Is it documented, tested and simple enough to change safely? |
| **Looks and feels right** | Does it match the canvas, and respond the way a hand expects? |

- **Before the design.** The answers are part of the proposal. Checked only at the end, they find mistakes that are already built in.
- **Checked by a hook** (`.claude/hooks/plan_gate.py`). Source can't be edited or committed before the owner has approved a plan, made in plan mode, with
  every line above answered as a table row. One that leaves a line out comes back unseen. An approval lasts until the next commit. The hook can't tell a true
  answer from a made-up one, or see every edit made from the shell: a refusal, or its silence, is never a reason to go another way.
- **With evidence:** a measurement where there's something to measure, on the real device where it matters. "Should be fine" is a no.
- **An unknown means it isn't done.** Find out, or say it isn't finished and why. "Done" comes with the same list and what proved each line.
- **It's your job.** The owner shouldn't have to ask for any of it, or find what's missing by using it.

## The rules

1. **The hub is the source.** It reads the devices, decides what a reading means and owns settings, history and thresholds.
   The apps, the server and the hub's own screens show what it says. If a client needs a derived value, the hub works it
   out and sends it. The fan's board holds no state or decisions: it presses buttons and reports.
   One exception: **the server is the source for the van's locks and engine.** They're worked through Ram's cloud, and the hub usually has no internet.
2. **Software never limits a device.** No guards, run limits, preconditions or rate limits. Commands go straight through.
3. **A press works now or fails now.** Show it at once and carry it out, even while the lid or another change is under way. If it can't
   get there, say so straight away. Never drop one silently, and never keep one to carry out later.
4. **The [design canvas](https://claude.ai/artifact/WtWsi7FxYUmY3EvXGjc2Sk) is the source of truth for every screen.** What's drawn on a
   screen's page (Phone, Hub, Watch, CarPlay) is what the app must look like. If the code differs, the code is wrong.
   **Work in progress goes on a page of its own, `<screen>::<feature>`** (`Phone::Graph touch`), never on the screen's page. When the
   work is done it's merged into `<screen>` and its page is deleted. No UI code without the owner's yes to that page (`/new-ui`, before
   drawing a mockup too). Colours, type and spacing come from `design/tokens.json`, mockups included.
5. **Screens show data only.** No advice, hints or filler. The dish is **Space Beam** wherever a person reads it; "Starlink" is
   for code and logs. The heater burns gasoline, never "diesel".
6. **Offline is normal.** The hub usually has no internet.
7. **No hacks.** Nothing that only makes something look like it works. An honest empty state is fine.

## Working here

- **A plan isn't a go.** Agreeing with a plan or asking a question isn't permission to change code. Wait for "go", and keep the
  agreed order.
- **Find the cause first** (`/diagnose`): logs, then a failing test, then the fix. Don't name a cause you haven't measured.
- **Research before building** (`/before-building`). Before proposing or writing any new mechanism (a script, queue, retry, timer, cache, tracker,
  wrapper), find out whether a setting, a built-in of a tool already here, or deleting something does it, and **try it**. "It can't do that"
  counts only once you've seen it fail. Show the owner what you checked with the proposal. After changing a setting, confirm it took effect.
- **Fit the architecture** (`/architecture`). Before proposing or writing anything that adds or moves a part, kind of data, storage, command path,
  connection, task, key or service, read `docs/ARCHITECTURE.md` and say how it fits. If it doesn't, the owner decides, before any code.
- **Look it up.** Manufacturer docs, reference decoders and `docs/DEVICES.md` before guessing. Work numbers out from specs;
  don't ask the owner to run experiments. Read `docs/HUB.md`, "Hardware", before asking about it.
- **Test on demand.** Trigger timed behaviour from a test or a console command; don't wait it out.
- **Every failure leaves a log line** that reaches `task logs`: a failed connection, a dropped or refused command, a retry given up.
  Once, not on every retry. A line about a command starts `cmd <8 characters of its id>: `, so `task trace` finds it. Never tokens
  or location.
- **Read the owner's edits first.** If they say they changed a file, `git diff` it before touching it.

## Checks

What to run. Passing them isn't being done: that's "What done means".

`task check` runs every linter, test, type check and build, skipping what hasn't changed since it last passed. CI runs its parts, each
when something it reads changes (`paths` in `.github/workflows`), so Siri's tests run there only when Siri's own files do. **A test that
reads a new file or folder** needs it added to that task's `sources` in `Taskfile.yml` and its workflow's `paths`, or it's skipped when it
shouldn't be. The same goes for a file or folder that goes into an install, and its deploy task.

| Changed | Also |
|---|---|
| Hub hardware code (`firmware/src`) | `task hub:deploy`, then check the live hub (`/hub-hardware`) |
| How the app or watch looks | Look at it: `task app:sim`, `task app:sim:watch` (demo data) |
| Anything a person sees, on any screen | It looks like its `<screen>::<feature>` page in every state, and that page is merged into `<screen>`, before the commit (`/new-ui`, "Merge it") |

- A commit runs the linters and tests for the parts it touches (`.githooks`). One that adds a source file needs a `Checked:` line
  (`/before-building`), and one that leaves a doc about its files alone needs a `Docs:` line (`/docs`). Never skip it with `--no-verify`. If it isn't on,
  run `task setup`.
- **Any lint finding fails.** Fix the code; `task fmt` fixes layout. Turn a rule off only where it's wrong, with the reason beside it.
- A rule here that a script could check belongs in `scripts/rules`.

Say what you checked and what you didn't.

## Installing and committing

- **The owner installs the apps.** Never `deploy.sh`, `task app:deploy` or `task deploy` (everything); say it's ready.
- **Never say a build is ready to install with example secrets in it.** A worktree uses the main checkout's real files
  (`README.md`, "Setup"); if one is missing, copy it from there, never from the example.
- Updating the hub over Wi-Fi is fine without asking. Checks after it only read.
- Commit finished work without asking, one topic each. Don't push unless asked, and don't offer to. This repo is public: no secrets, addresses
  or location.

## Generated: change the source, not the file

| File | Source | Command |
|---|---|---|
| `firmware/src/theme.h`, the token block in `Juno/Theme.swift` | `design/tokens.json` | `task design` |
| `firmware/src/fonts/` | `design/tokens.json`, `design/fonts` | the same |
| `firmware/src/pictures.cpp`, the pictures in `PhoneWidgets/Assets.xcassets` | `design/pictures` | the same |
| `Juno.xcodeproj` (ignored) | `project.yml` | `xcodegen generate` |

## Docs

They describe **what exists now**, for someone about to change or run it. Keeping them right is part of every change (`/docs`):

| You changed | Update |
|---|---|
| Who owns data, how it moves, a connection, task, key, or where code belongs | `docs/ARCHITECTURE.md` |
| The hub, the fan or its board | `docs/HUB.md` |
| Anything sent between hub, server and apps | `docs/MESSAGES.md` |
| A notification | `docs/NOTIFICATIONS.md` |
| How a screen looks | `docs/DESIGN.md` |
| What's known about a device | `docs/DEVICES.md` |
| A device, folder, task, setup step or doc | `README.md` |
| The Mac probe; a patched library; the hub's fonts | `scripts/README.md`; `firmware/patches/README.md`; `design/fonts/README.md` |
| A rule or a way of working | This file, `.claude/rules` or `.claude/skills` |

- **Same commit.** After a change, read the section about it and fix what's no longer true. A lesson that cost time goes under
  "Things that have bitten us" in `docs/HUB.md`, in a line or two.
- **A wrong doc is a bug.** If a doc and the code disagree, find out which is right and fix it, even if it isn't your task.
- **Only what's useful.** No plans, phases, status, dated diary entries or "was, now is": git has the history. Plans go in
  `docs/internal` and are deleted once built. If the code says it as clearly, leave it out. Cut a line that helps nobody.
- **Say it once.** Link to it from elsewhere. No new doc if a section will do.
- **From code,** point at a heading: `docs/HUB.md, "Roof fan"`. Never a section number.
- `task docs:check` (part of `task test`) finds dead links, names that don't exist, and message fields, settings, endpoints,
  notifications, server tables, hub tasks and keys nobody described. It also compares the numbers listed in `scripts/docs/facts.go`, and every
  notification's level and thresholds, with the code. A new number in a doc that the code sets gets a line there.
- **It can't tell whether a sentence is true:** that's on you. If you find a wrong name or number it let through, add the check too.
