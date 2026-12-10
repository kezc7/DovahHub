"""The self-test's step list (DKS-23) is one list: src/features/keepsakes/core/SelfTest.h's kSteps. The runner (src/features/keepsakes/SelfTest.cpp)
runs each of them, and PLAYTHROUGH.md's "Self-test" section tells a tester what each one checks."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def steps() -> list[str]:
    header = (ROOT / "src/features/keepsakes/core/SelfTest.h").read_text(encoding="utf-8")
    block = header[header.index("kSteps{") :]
    block = block[: block.index("} };")]
    return re.findall(r'\{\s*"([a-z-]+)",', block)


class SelfTestSteps(unittest.TestCase):
    def test_the_list_is_the_cards(self):
        self.assertEqual(steps(), ["trophy", "poster", "letter-open", "letter-write", "correspondence", "courier", "noticed", "guesses", "cleanup"])

    def test_the_runner_runs_each_step(self):
        runner = (ROOT / "src/features/keepsakes/SelfTest.cpp").read_text(encoding="utf-8")
        for step in steps()[:-1]:  # cleanup is the runner's "else"
            self.assertIn(f'step == "{step}"', runner, step)
        self.assertIn("StepCleanup()", runner)

    def test_the_playthrough_explains_each_step(self):
        text = (ROOT / "src" / "features" / "keepsakes" / "PLAYTHROUGH.md").read_text(encoding="utf-8")
        self.assertIn("## Self-test", text)
        section = text[text.index("## Self-test") :]
        section = section[: section.index("\n## ", 3)]
        for step in steps():
            self.assertRegex(section, rf"\| `{re.escape(step)}` \|", step)
        self.assertIn("/keepsakes selftest", section)
        self.assertIn("bSelfTest=1", section)
        self.assertIn("SELFTEST keepsakes DONE", section)

    def test_it_works_through_the_pump(self):
        runner = (ROOT / "src/features/keepsakes/SelfTest.cpp").read_text(encoding="utf-8")
        self.assertNotIn("AddTask", runner)
        self.assertNotIn("AddUITask", runner)
        self.assertIn("gamethread::", runner)


if __name__ == "__main__":
    unittest.main()
