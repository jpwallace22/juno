#!/usr/bin/env python3
"""Claude Code hook (PreToolUse): asks the owner before a command that can move the van's real fan or heater,
or install Juno on the phone and watch. Everything else passes.

It catches accidents. It can't see inside a script or a program that opens its own connection, so the rule in
CLAUDE.md stands on its own. Console commands are let through by name: anything not known to be harmless asks.

Tests: python3 -m unittest discover -s .claude/hooks
"""

import json
import re
import shlex
import sys

# Hub console commands that never reach the fan or heater (firmware/src/main.cpp, printHelp).
HARMLESS = re.compile(
    r"help|report|mode|clients|problems|problem (kinds|(raise|clear|release) [\w-]+)|settings|memory|crash|dish|visit|idle"
    r"|restart|history( \d+)?|fan|fan (release|take)|ble retry|screen|screen (reset|page \w+|stress \d+)"
    r"|touch log (on|off)|log (gatt|bthome) (on|off)"
)
# Whatever talks to a console: the hub's over Wi-Fi, or either board's over USB.
CONSOLE = re.compile(
    r"(?<![\w./-])(?:nc|ncat|netcat|telnet|socat)(?=\s)|/dev/tcp/|/dev/(?:cu|tty)\.|\btask\s+hub:console(?::usb)?\b"
    r"|\bpio\s+device\s+monitor\b"
)
FEEDS = {"echo", "printf", "sleep", "cd", "true"}


def payload(text):
    """What `text` (the shell before a console) would type into it, or None if that can't be told."""
    lines = []
    for part in re.split(r"[;&|\n]+", quoted_safe(text)):
        part = restore(part).strip().strip("(){}").strip()
        if not part:
            continue
        try:
            words = shlex.split(part)
        except ValueError:
            return None
        if not words:
            continue
        if words[0] not in FEEDS:
            return None
        if words[0] in ("echo", "printf"):
            args = [w for w in words[1:] if not re.fullmatch(r"-[neE]+", w)]
            said = [" ".join(args)] if words[0] == "echo" else args
            for s in said:
                lines += [x.strip() for x in re.split(r"\\r|\\n|[\r\n]", s.replace("%s", "")) if x.strip()]
    return lines


MARKS = {";": "\x01", "&": "\x02", "|": "\x03", "\n": "\x04"}


def quoted_safe(text):
    """`text` with the separators inside quotes hidden, so it can be split on the real ones."""
    return re.sub(r"'[^']*'|\"(?:\\.|[^\"\\])*\"", lambda m: "".join(MARKS.get(c, c) for c in m.group()), text)


def restore(text):
    for real, mark in MARKS.items():
        text = text.replace(mark, real)
    return text


def console_reason(command):
    end = 0
    for m in CONSOLE.finditer(command):
        before = command[end : m.start()]
        if end:  # past the previous console's own arguments and what reads its answer
            before = re.split(r";|\n|&&", before, maxsplit=1)[1:]
            before = before[0] if before else ""
        after = re.split(r"[;&|\n]", command[m.end() :], maxsplit=1)[0]
        end = m.end()
        if m.group() in ("nc", "ncat", "netcat") and re.search(r"\s-\w*z", after):
            continue  # only checks the port
        typed = None if "<" in after else payload(before)
        if not typed or not all(HARMLESS.fullmatch(t) for t in typed):
            return "This types into a console that can run the real fan and heater, and isn't known to be harmless."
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
    return console_reason(command)


def main():
    try:
        why = reason(json.load(sys.stdin)["tool_input"].get("command", ""))
    except Exception as e:  # a broken guard asks; it never waves things through
        why = f"The fan and heater guard failed ({e})."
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
