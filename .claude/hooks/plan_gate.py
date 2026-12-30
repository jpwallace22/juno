#!/usr/bin/env python3
"""Claude Code hook: no source is changed before the owner has approved a plan that answers every line of CLAUDE.md,
"What done means".

- A plan that leaves a line out goes back to Claude, and the owner never sees it (PreToolUse, ExitPlanMode).
- An approved one is noted with the commit it was made on (PostToolUse, ExitPlanMode), so the next commit ends it.
- Without one, Claude's edits to source are refused (PreToolUse, Edit and Write), and so is its commit, which also catches
  what a shell command changed (`plan_gate.py commit`, from .githooks/commit-msg, with the staged files on stdin).

It sees that a line is answered, not whether the answer is true.

Tests: python3 -m unittest discover -s .claude/hooks
"""

import json
import os
import re
import subprocess
import sys
from pathlib import Path

SOURCE = re.compile(
    r"\.(?:swift|cpp|c|h|ts|go|py|sh)$|^\.githooks/|^\.claude/settings\.json$|(?:^|/)(?:platformio\.ini|Taskfile\.yml|project\.yml)$"
)
LEAST = 40  # characters: "Should be fine" isn't an answer
HOW = (
    'Go into plan mode (EnterPlanMode) and present a plan with every line of CLAUDE.md, "What done means", answered as a table'
    " row: `| **Works** | … |`. Don't make the change another way."
)


def git(root, *args):
    return subprocess.run(["git", *args], cwd=root, check=True, capture_output=True, text=True).stdout.strip()


def shared(tree):
    """The .git that all the worktrees of a repository share."""
    return Path(tree, git(tree, "rev-parse", "--git-common-dir")).resolve()


def noted(tree):
    """The commits plans were approved on, the latest last."""
    note = shared(tree) / "claude-approved-plans"
    return note, note.read_text().split() if note.exists() else []


def approve(tree):
    note, commits = noted(tree)
    note.write_text("\n".join([*commits, git(tree, "rev-parse", "HEAD")][-10:]))  # a few, for worktrees side by side


def approved(tree):
    return git(tree, "rev-parse", "HEAD") in noted(tree)[1]


def tree_of(path, root):
    """The worktree of this project that a file is in, or None."""
    folder = next(p for p in path.parents if p.is_dir())
    try:
        tree = Path(git(folder, "rev-parse", "--show-toplevel")).resolve()
    except subprocess.CalledProcessError:
        return None
    return tree if shared(tree) == shared(root) else None


def unanswered(root, plan):
    part = Path(root, "CLAUDE.md").read_text().split("## What done means", 1)[1].split("\n## ", 1)[0]
    names = re.findall(r"^\|\s*\*\*(.+?)\*\*\s*\|", part, re.M)
    if not names:
        raise ValueError("CLAUDE.md has no list")
    out = []
    for name in names:
        row = re.search(rf"^\|\s*\**{re.escape(name)}\**\s*\|(.*)\|\s*$", plan, re.M | re.I)
        said = row.group(1).strip() if row else ""
        if len(said) < LEAST:
            out.append(f'{name}: "{said}" can\'t be checked' if said else f"{name}: not answered")
    return out


def reason(root, event):
    """Why this is refused, or None."""
    tool, given = event["tool_name"], event["tool_input"]
    if tool == "ExitPlanMode":
        if event["hook_event_name"] == "PostToolUse":
            approve(event.get("cwd") or root)
            return None
        missing = unanswered(root, given.get("plan") or Path(given["planFilePath"]).read_text())
        return "The owner hasn't been shown this plan. " + "; ".join(missing) + ". " + HOW if missing else None
    path = Path(os.path.realpath(given.get("file_path") or given["notebook_path"]))
    tree = tree_of(path, root)
    if not tree or not SOURCE.search(str(path.relative_to(tree))) or approved(tree):
        return None
    return "No approved plan since the last commit, so source can't be changed. " + HOW


def main():
    root = os.environ.get("CLAUDE_PROJECT_DIR") or os.getcwd()
    if sys.argv[1:] == ["commit"]:
        source = [f for f in sys.stdin.read().split("\n") if SOURCE.search(f)]
        if source and not approved(os.getcwd()):
            sys.exit(
                "Not committed. Source without a plan the owner approved since the last commit:\n"
                + "\n".join(source)
                + "\n"
                + HOW
            )
        return
    try:
        why = reason(root, json.load(sys.stdin))
    except Exception as e:  # broken, it refuses; it never waves things through
        why = f"The plan check failed ({e!r}). Tell the owner."
    if why:
        out = {"hookEventName": "PreToolUse", "permissionDecision": "deny", "permissionDecisionReason": why}
        print(json.dumps({"hookSpecificOutput": out}))


if __name__ == "__main__":
    main()
