import json
import subprocess
import sys
import unittest
from pathlib import Path

from ask_before_devices import reason

HUB = "nc -w 5 junohub.local 23"

ASKS = [
    f"echo 'heater on' | {HUB}",
    f"(sleep 1; printf 'heater temp 70\\r\\n'; sleep 2) | {HUB}",
    f"printf 'report\\r\\nheater off\\r\\n' | {HUB}",
    f"""printf 'fan {{"mode":"auto"}}\\r\\n' | {HUB}""",
    f"echo fan calibrate | {HUB}",
    f"echo 'touch hold 400 200 50' | {HUB}",
    f"echo report | {HUB}; echo 'heater on' | {HUB}",
    f"echo report | {HUB} && echo 'heater on' | {HUB}",
    f"{HUB} <<< 'heater on'",
    f"{HUB} <<EOF\nheater on\nEOF",
    "echo 'heater on' | task hub:console",
    "echo 'press power' > /dev/cu.usbserial-1",
    "echo test > /dev/cu.usbserial-1",
    "exec 3<>/dev/tcp/junohub.local/23; echo 'heater on' >&3",
    'curl -X POST "$JUNO_SERVER/cmd" -d \'{"id":"1","heater":{"on":true}}\'',
    'echo \'{"t":"cmd"}\' | websocat wss://example.dev/app',
    'echo \'{"t":"cmd"}\' | task live',
    "cd scripts && go run . fan press power",
    "cd scripts && go run . fan -t 30s press faster 3",
    "task probe -- fan do auto 5 auto",
    "scripts/probe fan times 100/50",
    """task probe -- hub '{"mode":"vent"}'""",
    """cd scripts && go run . hub -t 20s '{"speed":3}'""",
    'scripts/probe hub "$CMD"',
    "task app:sim:real",
    "task app:sim:real --force",
    "./sim.sh -demoEmpty -liveHub",
    "echo 'heater on' | task hub:console:usb",
    "xcrun simctl launch booted com.justinwallace.juno.watchkitapp -liveHub",
    "./deploy.sh",
    "cd juno && sh deploy.sh -v",
    "task app:deploy",
    "task deploy",
    "task check deploy",
    "task --yes deploy",
    "task lint app:sim:real",
]
PASSES = [
    f'echo "$CMD" | {HUB}',
    f"cat commands.txt | {HUB}",
    f"(echo report; cat commands.txt) | {HUB}",
    f"{HUB} < commands.txt",
    HUB,
    "/usr/bin/true; telnet junohub.local 23",
    "pio device monitor",
    "task hub:console:usb",
    "task hub:console",
    f"printf 'propane full\\r\\n' | {HUB}",
    f"printf 'fan stress 5\\r\\n' | {HUB}",
    f"echo 'test watchdog' | {HUB}",
    f"echo report | {HUB} | grep 'heater on'",
    f"(sleep 1; printf 'report\\r\\n'; sleep 2) | {HUB}",
    f"(sleep 1; printf 'fan release\\r\\n'; sleep 2) | {HUB} >/dev/null",
    f"printf '%s\\r\\n' report clients | {HUB} | grep heater",
    f"echo report | {HUB} | tail -5; echo 'history 20' | {HUB}",
    f"echo 'screen page heater' | {HUB}",
    "nc -z junohub.local 23",
    "task hub:deploy",
    "task server:deploy",
    "task check --force",
    "echo report | task hub:console:usb",
    "task hub:check-bluetooth",
    "task test",
    "task logs -- -since 3h",
    "timeout 5 task live",
    "task app:sim:watch",
    "task probe -- heater",
    "task probe -- hub",
    "cd scripts && go run . hub -t 9s | tail -3",
    "cd scripts && go run . hub -t 9s 2>&1",
    "cd scripts && go run . fan update",
    "cd scripts && go test ./...",
    "git commit -m 'Heater on the watch: press and hold'",
    "grep -rn liveHub Juno Watch",
    "cat deploy.sh",
    'curl -s "$JUNO_SERVER/snapshot"',
    "go run ./cmd/tool",
    "rsync -a a b",
]


class Guard(unittest.TestCase):
    def test_asks(self):
        for c in ASKS:
            with self.subTest(c):
                self.assertIsNotNone(reason(c))

    def test_passes(self):
        for c in PASSES:
            with self.subTest(c):
                self.assertIsNone(reason(c))

    def run_hook(self, stdin):
        script = Path(__file__).with_name("ask_before_devices.py")
        return subprocess.run([sys.executable, script], input=stdin, capture_output=True, text=True, check=True).stdout

    def test_as_claude_code_runs_it(self):
        out = self.run_hook(json.dumps({"tool_name": "Bash", "tool_input": {"command": "task app:deploy"}}))
        self.assertEqual(json.loads(out)["hookSpecificOutput"]["permissionDecision"], "ask")
        self.assertEqual(self.run_hook(json.dumps({"tool_name": "Bash", "tool_input": {"command": "ls"}})), "")

    def test_a_broken_guard_asks(self):
        self.assertIn('"ask"', self.run_hook("not json"))


if __name__ == "__main__":
    unittest.main()
