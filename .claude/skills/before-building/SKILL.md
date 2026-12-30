---
name: before-building
description: Research to do before writing any new mechanism in Juno - a script, queue, retry, timer, cache, state machine, tracker, wrapper, parser, patch, hook, check or new source file. Use before proposing or planning it, not only before coding, and when asked to fix something that seems to need new code.
---
# Before building something

Most of what got overbuilt here already existed in a tool the repo uses. Find that first. The order matters: stop at the first that works.

## 1. Say what's needed

One sentence, about the result and not the mechanism: "a failed deploy doesn't reinstall what's done", not "a record of what was installed".

Then what good means for it: every line of the table in `CLAUDE.md`, "What done means", with numbers where there are any ("keeps up with a moving finger:
under 50 ms a step"). They decide between designs, so they come before one.

## 2. Look for what already does it

1. **Nothing.** Does it happen, and does it matter? Check the logs. Can deleting something fix it?
2. **A setting.** Every library and tool involved: its options, limits and defaults, in the installed version's source or docs.
3. **A built-in** of what the repo already uses: Task, Git, PlatformIO, NimBLE, LVGL, ESP-IDF, Swift and iOS, Cloudflare, Go.
4. **This repo.** Search for something that does it, or nearly.
5. **A small, maintained library.**

Memory isn't research. Read the source or the docs, and note where.

## 3. Try it

Run the built-in on the real case, in a scratch folder. **"X can't do that" counts only once you've seen it fail**, on the installed version.
A gap that's rare and has an easy way out isn't a reason to build.

## 4. Say what you found, before any code

In plan mode, as the plan:

- What's needed, in the one sentence, and what good means for it.
- What you checked, where, and what happened when you tried it.
- The choice: the first of the five that works. If it's new code, what exactly the others lack, and the least code that fills it.

Then wait for the owner's go, unless they've already given it for this.

## 5. Record it

A commit of an agent's that adds a source file needs a line in its message, or `.githooks/commit-msg` refuses it:

    Checked: Task's `sources` (tried: survives failure and Ctrl-C), so no script

Be specific enough that the owner can disagree. If nothing could have done it (a new page, say), say so and why.

## What it looks like when it's skipped

- Lost Bluetooth messages: a send queue was planned. The library's buffer pool was at its default of 12.
- Skipping finished installs: a script kept fingerprints, because Task "would remember one that was killed". Nobody had tried it. Task does it.
- Late taps: a 4 s Bluetooth timeout was added. iPhones refuse it, and nobody had checked that it took effect.
