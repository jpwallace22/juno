---
name: docs
description: Keep all of Juno's docs true. Use at the end of every change to code, settings, tasks or tools, before committing it, and when asked to update, check or review the docs.
---
# Keep the docs true

## After a change

1. **Find what describes it.** The table in `CLAUDE.md`, "Docs", then search for it by every name it has:
   `grep -rn "NAME" --include='*.md' README.md CLAUDE.md docs .claude scripts firmware/patches design/fonts`. Search for old names and
   old numbers too. That reaches `docs/internal` and `docs/DEVICES.local.md`, which git ignores.
2. **Read each section it turns up,** not only the line. Is every sentence still true? Tables, diagrams and numbers too.
3. **Fix it in the same commit.** Replace what was wrong; don't add a note beside it.
4. **Comments** that state the changed fact are docs too.
5. `task docs:check`.

Then the private ones, if they're there: `docs/internal/PORTFOLIO.md` for meaningful work, the bug list (`/bugs`), and any plan there that this
change finished or made wrong.

## The commit

`.githooks/commit-msg` works out which docs a commit's files belong to. For each one the commit doesn't change, the message says why it's still true:

    Docs: HUB.md, DESIGN.md still true: same behaviour, the page's code only moved

Write that after reading them, not instead.

## Checking all of them

When asked whether the docs are right, go doc by doc: every tracked `.md` (`git ls-files '*.md'`). For each statement that names a value, a
file, an order or an owner, find it in the code. Report what was wrong, what you fixed, and what you couldn't check from here
(the hardware, Cloudflare's settings, the real devices). `task docs:check` passing isn't an answer: it sees names and the numbers in `scripts/docs/facts.go`, not meaning.

**When you find a wrong one, ask why the checker missed it.** A wrong name or number that a script could compare gets a check in the same commit:
a number is one line in `scripts/docs/facts.go`. Then put the mistake back and see the check fail.
