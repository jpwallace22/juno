import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HOOK = Path(__file__).with_name("plan_gate.py")
LINES = ["Works", "Performs", "Looks and feels right"]
LIST = (
    "# X\n\n## What done means\n\n| | What |\n|---|---|\n"
    + "".join(f"| **{n}** | ? |\n" for n in LINES)
    + "\n## Next\n\n| **Other** | no |\n"
)
GOOD = "12 s in all, against the 15 s that watchOS allows, shown by a test with a fake clock"


def plan(**said):
    return "# Plan\n\n| | |\n|---|---|\n" + "".join(f"| **{n}** | {said.get(n.split()[0], GOOD)} |\n" for n in LINES)


class PlanGate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name).resolve()
        (self.dir / "CLAUDE.md").write_text(LIST)
        self.git("init", "-q")
        self.commit()

    def git(self, *args):
        who = ["-c", "user.name=t", "-c", "user.email=t@example.com", "-c", "core.hooksPath=/dev/null"]
        env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}  # the commit hook's own
        subprocess.run(["git", *who, *args], cwd=self.dir, check=True, env=env)

    def commit(self):
        self.git("commit", "-q", "--allow-empty", "-m", "x")

    def run_hook(self, text, *args):
        env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        env["CLAUDE_PROJECT_DIR"] = str(self.dir)
        return subprocess.run(
            [sys.executable, "-B", HOOK, *args], input=text, text=True, capture_output=True, cwd=self.dir, env=env
        )

    def refusal(self, tool, event="PreToolUse", **tool_input):
        r = self.run_hook(json.dumps({"hook_event_name": event, "tool_name": tool, "tool_input": tool_input}))
        self.assertEqual(r.returncode, 0, r.stderr)
        if not r.stdout:
            return None
        out = json.loads(r.stdout)["hookSpecificOutput"]
        self.assertEqual(out["permissionDecision"], "deny")
        return out["permissionDecisionReason"]

    def approve(self):
        self.refusal("ExitPlanMode", "PostToolUse", plan=plan())

    def edit(self, path, tool="Edit"):
        return self.refusal(tool, file_path=str(self.dir / path))

    def test_a_plan_needs_every_line(self):
        self.assertIsNone(self.refusal("ExitPlanMode", plan=plan()))
        self.assertIn("Works", self.refusal("ExitPlanMode", plan="Move it into JunoKit"))
        for vague in ("", "Should be fine", "N/A", "TBD"):
            why = self.refusal("ExitPlanMode", plan=plan(Performs=vague))
            self.assertIn("Performs", why)
            self.assertNotIn("Works:", why)

    def test_a_plan_known_only_by_its_file(self):
        (self.dir / "p.md").write_text(plan())
        self.assertIsNone(self.refusal("ExitPlanMode", planFilePath=str(self.dir / "p.md")))

    def test_source_waits_for_an_approved_plan(self):
        for path in ("Juno/Van.swift", "firmware/src/a.cpp", ".githooks/commit-msg", ".claude/settings.json"):
            self.assertIn("plan", self.edit(path))
        self.assertIsNotNone(self.edit("a.swift", "Write"))
        self.refusal("ExitPlanMode", plan=plan())  # shown, not approved yet
        self.assertIsNotNone(self.edit("a.swift"))
        self.approve()
        self.assertIsNone(self.edit("a.swift"))

    def test_a_commit_ends_the_approval(self):
        self.approve()
        self.commit()
        self.assertIsNotNone(self.edit("a.swift"))

    def test_a_worktree_is_the_same_project(self):
        with tempfile.TemporaryDirectory() as other:
            tree = Path(other).resolve() / "w"
            self.git("worktree", "add", "-q", str(tree))
            path = str(tree / "new" / "a.swift")
            self.assertIsNotNone(self.refusal("Write", file_path=path))
            self.approve()  # on the commit the worktree starts from
            self.assertIsNone(self.refusal("Write", file_path=path))

    def test_docs_and_files_elsewhere_are_free(self):
        self.assertIsNone(self.edit("docs/HUB.md"))
        self.assertIsNone(self.refusal("Write", file_path="/private/tmp/try.py"))

    def test_a_commit_of_source_needs_it_too(self):
        r = self.run_hook("docs/HUB.md\nJuno/Van.swift\n", "commit")
        self.assertEqual(r.returncode, 1)
        self.assertIn("Juno/Van.swift", r.stderr)
        self.assertEqual(self.run_hook("docs/HUB.md\n", "commit").returncode, 0)
        self.approve()
        self.assertEqual(self.run_hook("Juno/Van.swift\n", "commit").returncode, 0)

    def test_broken_it_refuses(self):
        self.assertIn("deny", self.run_hook("{").stdout)
        (self.dir / "CLAUDE.md").write_text("no list")
        self.assertIsNotNone(self.refusal("ExitPlanMode", plan=plan()))


if __name__ == "__main__":
    unittest.main()
