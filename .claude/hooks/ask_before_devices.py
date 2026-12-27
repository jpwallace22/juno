#!/usr/bin/env python3
"""Claude Code hook (PreToolUse): asks the owner before a command that can move the van's real fan or heater,
work its locks or engine, or install Juno on the phone and watch. Everything else passes.

It catches accidents. It can't see inside a script or a program that opens its own connection, so the rule in
CLAUDE.md stands on its own. Consoles are free to use: only a line that moves the fan or heater asks.

Tests: python3 -m unittest discover -s .claude/hooks
"""

import json
import re
import sys

# Console lines that move the fan or heater (firmware/src/main.cpp and fan-board/src/main.cpp), where a line starts:
# after a quote, a line break or echo.
MOVES = re.compile(
    r"""(?:^|["'\n]|\\n|\\r|\becho\s)\s*"""
    r"""(?:heater\s+(?:on|off|mode|temp|gear)\b|fan\s+(?:calibrate\b|\\?\{)|touch\s+(?!log\b)\w|press\s+\w"""
    r"""|(?:test|freeze(?:\s+hard)?)\s*(?:["'\n|>]|\\|$))"""
)
# Whatever talks to a console: the hub's over Wi-Fi, or either board's over USB.
CONSOLE = re.compile(
    r"(?<![\w./-])(?:nc|ncat|netcat|telnet|socat)(?=\s)|/dev/tcp/|/dev/(?:cu|tty)\.|\btask\s+hub:console(?::usb)?\b"
    r"|\bpio\s+device\s+monitor\b"
)

# A request that sends something: a plain `curl …/van` only reads.
WRITES = re.compile(r"\b(?:curl|wget|xh|https?)\b[^|;&]*(?:\s(?:-d|--data\S*|--json|--post-\S+|-T|-F)\b|\bPOST\b)")
# Running something that signs in to Ram's cloud (docs/internal/ram, py-uconnect). Reading its files doesn't ask.
RAM = re.compile(
    r"\bram/venv/bin/\w|\bpython[\d.]*\s+(?:-\S+\s+)*\S*\bram/\S+\.py\b|\bcd\s+\S*\bram/?(?=[\s;&]).*\bpython"
    r"|\b(?:import|from)\s+py_uconnect\b",
    re.S,
)


def console_reason(command):
    """Using a console never asks; only a line in plain sight that moves the fan or heater does."""
    typed = re.sub(r"\|\s*(?:grep|rg|awk|sed)\b[^|;&\n]*", "", command)  # reading the answer isn't typing
    if CONSOLE.search(typed) and MOVES.search(typed):
        return "This types a command for the real fan or heater into a console."
    return None


def reason(command):
    """Why `command` needs the owner's yes, or None."""
    if re.search(r"/cmd\b", command) and re.search(r"\b(curl|wget|xh|https?)\b", command):
        return "This posts a command to the server, which passes it to the real fan or heater."
    if re.search(r"\|\s*(websocat\b|task\s+live\b)|\b(websocat|task\s+live)\b[^|;&\n]*<", command):
        return "This sends messages on Juno's live link, which can run the real fan and heater."
    if re.search(r"\b(go\s+run|probe)\b[^;&|\n]*\bfan\b(\s+-\S+(\s+\d\S*)?)*\s+(press|do|times|timing)\b", command):
        return "This presses the real fan's buttons."
    if re.search(r"\b(go\s+run|probe)\b[^;&|\n]*\shub\b(\s+-\S+(\s+\d\S*)?)*\s+[^\s;&|<>\-\d]", command):
        return "This has the hub run a command on the real fan."
    if re.search(
        r"\btask\b[^;&|\n]*\sapp:sim:real(?![\w:-])|\b(simctl|open|sim-watch\.sh|sim\.sh)\b[^;&|\n]*-liveHub\b", command
    ):
        return "This runs Juno in the simulator against the real van: its buttons work the real fan and heater."
    if re.search(
        r"\btask\b[^;&|\n]*\s(app:)?deploy(?![\w:.-])|(^|[;&|(]|\b(ba|z)?sh)\s*(\S*/)?deploy\.sh\b|\bdevicectl\b.*\binstall\b",
        command,
    ):
        return "This installs Juno on the owner's phone or watch. The owner does that."
    if WRITES.search(command) and re.search(r"[\w}\"'.]/van\b(?![/.])", command):
        return "This posts a command to the server, which can lock, unlock, start or stop the real van."
    if RAM.search(command):
        return "This signs in to Ram's cloud, which can lock, unlock, start or stop the real van."
    if re.search(r"\btask\b[^;&|\n]*\sserver:dev(?![\w:-])|\bwrangler\s+dev\b", command):
        return "This runs the server here: with Ram's sign-in it can lock, unlock, start or stop the real van."
    return console_reason(command)


def main():
    try:
        why = reason(json.load(sys.stdin)["tool_input"].get("command", ""))
    except Exception as e:  # a broken guard asks; it never waves things through
        why = f"The guard for the fan, heater and van failed ({e})."
    if why:
        print(
            json.dumps(
                {
                    "hookSpecificOutput": {
                        "hookEventName": "PreToolUse",
                        "permissionDecision": "ask",
                        "permissionDecisionReason": why + " Needs the owner's yes for this exact action.",
                    }
                }
            )
        )


if __name__ == "__main__":
    main()
