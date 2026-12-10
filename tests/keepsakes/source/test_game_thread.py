"""The suite's game-thread pump (PUMP-RULE.md), checked in the source. Run from the repository root:
python -m unittest discover -s tests/source"""
import pathlib
import re
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
SHARED = ROOT / "third_party" / "dovah-api" / "DovahGameThread.h"
SOURCE = ROOT / "third_party" / "dovah-api" / "SOURCE"


def sources():
    for path in sorted(SRC.rglob("*")):
        if path.suffix in {".cpp", ".h"}:
            text = path.read_text(encoding="utf-8")
            # comments don't count
            yield path.relative_to(ROOT).as_posix(), re.sub(r"//[^\n]*", "", text)


def body(text, signature):
    """the body of the function whose signature matches the regex"""
    start = re.search(signature + r"[^{;]*\{", text)
    assert start, signature
    depth, i = 1, start.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
    return text[start.end():i - 1]


class GameThreadPump(unittest.TestCase):
    def test_no_skse_task_queue_for_game_work(self):
        """SKSE's AddTask and AddUITask both ran on worker threads in some load orders: Keepsakes uses neither"""
        found = [path for path, text in sources() if re.search(r"\b(AddTask|AddUITask)\s*\(", text)]
        self.assertEqual(found, [])

    def test_every_hop_goes_through_the_suite_pump(self):
        """only src/plugin/GameThread.cpp talks to the pump, through the shared header"""
        text = dict(sources())["src/plugin/GameThread.cpp"]
        self.assertIn('#include "DovahGameThread.h"', text)
        self.assertRegex(body(text, r"void\s+Run\s*\("), r"DovahGameThread::Post\(")
        users = [path for path, t in sources() if "DovahGameThread::" in t and path != "src/plugin/GameThread.cpp"]
        self.assertEqual(users, [])

    def test_the_pump_is_installed_at_post_load(self):
        """Install at kPostLoad, once every plugin (DovahHub included) is loaded"""
        main = dict(sources())["src/plugin/main.cpp"]
        self.assertRegex(main, r"case\s+SKSE::MessagingInterface::kPostLoad:\s*keepsakes::gamethread::Install\(\);")
        text = dict(sources())["src/plugin/GameThread.cpp"]
        self.assertIn('DovahGameThread::Install("DovahHubKeepsakes")', text)

    def test_later_waits_frames_not_a_chain(self):
        """Later posts, then posts again from the game thread: two frames, never a loop or a timer"""
        text = dict(sources())["src/plugin/GameThread.cpp"]
        later = body(text, r"void\s+Later\s*\(")
        self.assertEqual(len(re.findall(r"DovahGameThread::Post\(", later)), 2)
        self.assertNotRegex(later, r"\b(for|while)\b|sleep_for|std::thread")

    def test_save_generation_changes_on_load_and_new_game(self):
        files = dict(sources())
        main = files["src/plugin/main.cpp"]
        for message in ("kPreLoadGame", "kNewGame"):
            case = main.split(f"case SKSE::MessagingInterface::{message}:", 1)[1].split("break;", 1)[0]
            self.assertIn("keepsakes::gamethread::Forget();", case)
        pump = files["src/plugin/GameThread.cpp"]
        self.assertIn("++g_generation;", body(pump, r"void\s+Forget\s*\("))
        self.assertIn("return g_generation.load();", body(pump, r"std::uint32_t\s+SaveGeneration\s*\("))

    def test_every_shared_header_is_its_commits_copy_unchanged(self):
        """copied, not forked: each header in third_party/dovah-api, and each suite tool SOURCE lists, is the file at
        the commit its SOURCE row names, byte for byte but for line ends (git may check either out with CRLF). Never
        compared with a repository's latest commit or working tree, which move on without us (the suite's team rules)."""
        self.assertTrue(SHARED.exists())
        rows = [line.split() for line in SOURCE.read_text(encoding="utf-8").splitlines()
                if line.strip() and not line.startswith("#")]
        listed = sorted(row[0] for row in rows)
        headers = sorted(f"third_party/dovah-api/{p.name}" for p in SHARED.parent.glob("*.h"))
        self.assertEqual([p for p in listed if p.startswith("third_party/dovah-api/")], headers,
                         "every header has one SOURCE row")
        self.assertIn("tools/pex-header.py", listed)
        checked = 0
        for ours_path, repo, commit, path in rows:
            self.assertRegex(commit, r"^[0-9a-f]{40}$", ours_path)
            where = ROOT.parent / repo
            if not (where / ".git").exists():
                continue
            shown = subprocess.run(["git", "-C", str(where), "show", f"{commit}:{path}"], capture_output=True)
            self.assertEqual(shown.returncode, 0, f"{repo} has no {path} at {commit}")
            ours = (ROOT / ours_path).read_bytes().replace(b"\r\n", b"\n")
            theirs = shown.stdout.replace(b"\r\n", b"\n")
            self.assertEqual(ours, theirs, f"{ours_path} differs from {repo} {commit}")
            checked += 1
        if not checked:
            self.skipTest("none of the source repositories is beside this one")


if __name__ == "__main__":
    unittest.main()
