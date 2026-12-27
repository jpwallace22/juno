---
name: bugs
description: Record, update, list or clear bugs in Juno's bug list, docs/internal/BUGS.md. Use when the owner reports a bug or says to log one, when you find one that isn't part of the task at hand, when new evidence turns up about a listed one, and when a fix for a listed bug is finished.
---
# Bugs

`docs/internal/BUGS.md` holds open bugs only, in number order. Git ignores it, so what's deleted from it is gone.

Recording a bug isn't permission to fix it.

## Report one

1. **Look for it in the list.** If it's there, add the new evidence to it instead.
2. **Fill in what's known** from the owner's words, the code and the logs. Reading the logs is fine (`/diagnose`); a full diagnosis
   only if asked. Ask the owner only what they alone can know, such as what they saw and when.
3. **Take the number** on the `Next number` line, and raise that line by one. Numbers are never used again.
4. Add it at the end, and tell the owner its number and title.

### The format

```markdown
## 18. What goes wrong, as the owner would see it

**Status:** open. **Priority:** high.
**Found:** 2026-12-27 by Justin, using it. Not reproduced.
**Where:** the hub's screen, heater page (`onStep` in `firmware/src/heater_page.cpp`).

**What happens:** what it does, when, and what it should do instead.

**Evidence:** times, quoted log lines, measurements, command ids.

**Cause:** unknown.

**Next:** the next step: what to measure, or the fix and whether the owner has agreed to it.

**Done when:** what has to be seen for this to be over: a test that fails today, or a check on the real screen.
```

- **All of them, in this order.** Only **Evidence** can be left out, when there is none.
- **The heading and the Status line are read by `task bugs`:** keep them exactly in this shape. It lists an entry it can't read as `?`.
- **Status:** `open`, `fixing`, `fixed, to check` (with what's left to check), or `parked` (the owner said not now).
- **Priority:** `high` breaks a rule in `CLAUDE.md` or moves the fan or heater when it shouldn't; `normal` is wrong in daily use; `low` is
  rare or cosmetic. The owner's word wins.
- **Found:** the date, who or what found it (using it, the logs, a code review), and whether it's been reproduced.
- **Cause:** only what's been measured or read in the code. A guess is written as one: "Likely, not measured: …".
- Name functions and files, not line numbers. Dates in full, never "yesterday". No tokens or location.

## Update one

Change the entry so it's true now; don't add a diary to it. If part is fixed, cut that part and keep what's left. If it turns out to be two bugs,
give the second its own number.

## Clear one

1. **Check `Done when`, all of it.** If something is left, such as a look at the real screen or an install by the owner, set
   `fixed, to check` and say what.
2. **Keep what's worth keeping,** since the entry won't be in git: the cause goes in the fix's commit message, and a lesson that cost time in
   "Things that have bitten us" in `docs/HUB.md`.
3. **Delete the whole entry.** No "fixed" section, no strikethrough. Leave `Next number` alone.
4. **Search for its number** in the rest of the list and `docs/internal`, and fix what pointed at it.
5. Tell the owner which was cleared and what showed it was fixed.

One that turns out not to be a bug, or that the owner won't fix, is deleted the same way: say why. Never clear one because it
hasn't been seen lately, unless that's its `Done when`.

## List them

`task bugs`: priority, number, title, and the status when it isn't `open`. Show the owner its output; nothing else unless asked.
