"""The suite's game-thread pump (PUMP-RULE.md), checked in the source. Run from the repository root:
python -m unittest discover -s tests/keepsakes/source

DHUB-217: inside DovahHub, Keepsakes rides DovahHub's own pump (src/main.cpp installs it); these read Keepsakes' code."""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
SRC = ROOT / "src" / "features" / "keepsakes"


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
        """only src/features/keepsakes/GameThread.cpp talks to the pump, through the shared header"""
        text = dict(sources())["src/features/keepsakes/GameThread.cpp"]
        self.assertIn('#include "api/DovahGameThread.h"', text)
        self.assertRegex(body(text, r"void\s+Run\s*\("), r"DovahGameThread::Post\(")
        users = [path for path, t in sources() if "DovahGameThread::" in t and path != "src/features/keepsakes/GameThread.cpp"]
        self.assertEqual(users, [])

    def test_the_pump_is_dovahhubs_own(self):
        """DHUB-217: one pump in the DLL, DovahHub's; Keepsakes installs no second one"""
        self.assertIn('DovahGameThread::Install("DovahHub", true);', (ROOT / "src" / "main.cpp").read_text(encoding="utf-8"))
        text = dict(sources())["src/features/keepsakes/GameThread.cpp"]
        self.assertNotIn("DovahGameThread::Install(", text)

    def test_later_waits_frames_not_a_chain(self):
        """Later posts, then posts again from the game thread: two frames, never a loop or a timer"""
        text = dict(sources())["src/features/keepsakes/GameThread.cpp"]
        later = body(text, r"void\s+Later\s*\(")
        self.assertEqual(len(re.findall(r"DovahGameThread::Post\(", later)), 2)
        self.assertNotRegex(later, r"\b(for|while)\b|sleep_for|std::thread")

    def test_save_generation_changes_on_load_and_new_game(self):
        files = dict(sources())
        feature = files["src/features/keepsakes/Feature.cpp"]  # DHUB-217: DovahHub's load and new-game steps call these
        for step in ("OnPreLoadGame", "OnNewGame"):
            self.assertIn("gamethread::Forget();", body(feature, r"void\s+" + step + r"\s*\("))
        pump = files["src/features/keepsakes/GameThread.cpp"]
        self.assertIn("++g_generation;", body(pump, r"void\s+Forget\s*\("))
        self.assertIn("return g_generation.load();", body(pump, r"std::uint32_t\s+SaveGeneration\s*\("))

    # DHUB-217: the shared headers are DovahHub's src/api, pinned by tests/api-headers-source.cjs

if __name__ == "__main__":
    unittest.main()
