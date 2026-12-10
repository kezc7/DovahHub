# From DovahHeraldry (tools/localization), same author and licence; paths changed for Keepsakes (DHUB-217: inside DovahHub).
"""The translation coverage check fails on each kind of gap, and passes on the repository as it stands.

Run from the repository root:  python -m unittest discover -s tests/keepsakes/localization
"""
import importlib.util
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("coverage_check", ROOT / "tools/keepsakes/localization/coverage.py")
coverage = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(coverage)

GOOD_ROW = "Roll|Tirer au hasard|Würfeln|Casuale|Al azar|Losuj|Rastgele|随机|ランダム|무작위"


class Tree:
    """a minimal repository: the catalogue, its allowlists, one C++ file and the page"""

    def __init__(self, rows=(GOOD_ROW,), cpp='Error("roll");', script="t('Roll');", html='<b data-i18n="Roll">Roll</b>', not_text="", same=""):
        self.dir = tempfile.TemporaryDirectory()
        root = Path(self.dir.name)
        files = {
            "tools/keepsakes/localization/catalog.txt": "# header\n" + "\n".join(rows) + "\n",
            "tools/keepsakes/localization/same_as_english.txt": same,
            "tools/keepsakes/localization/not_player_text.txt": not_text,
            "src/features/keepsakes/Thing.cpp": cpp + "\n",
            coverage.PAGE + "/keepsakes.js": script + "\n",
            coverage.PAGE + "/locales.js": "root.DovahKeepsakesLocales = {'fr':{'Left in English':'x'}};\n",
            coverage.PAGE + "/index.html": "<div>" + html + "</div>\n",
        }
        for name, text in files.items():
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            (root / name).write_text(text, encoding="utf-8")
        self.root = root

    def __enter__(self):
        self.saved = coverage.ROOT, coverage.HERE
        coverage.ROOT, coverage.HERE = self.root, self.root / "tools/keepsakes/localization"
        return self

    def __exit__(self, *_):
        coverage.ROOT, coverage.HERE = self.saved
        self.dir.cleanup()

    def findings(self):
        _, counts, bypass = coverage.run()
        return {kind: sum(len(c[kind]) for c in counts.values()) for kind in ("missing", "identical", "english")}, bypass


class Coverage(unittest.TestCase):
    def test_a_clean_tree_passes(self):
        with Tree() as tree:
            counts, bypass = tree.findings()
            self.assertEqual(counts, {"missing": 0, "identical": 0, "english": 0})
            self.assertEqual(bypass, [])

    def test_missing_identical_and_english_are_caught(self):
        with Tree(rows=("Roll|Roll|Würfeln||Al azar|Losuj|Rastgele|随机|ランダム|무작위", "Keep when rolling|Keep beim Würfeln|Beim Würfeln behalten|Mantieni|Mantener|Zachowaj|Koru|保留|固定|유지")) as tree:
            counts, _ = tree.findings()
            self.assertEqual(counts["missing"], 1)
            self.assertEqual(counts["identical"], 1)
            self.assertEqual(counts["english"], 1)

    def test_the_allowlist_lets_native_words_through(self):
        with Tree(rows=("Roll|Roll|Würfeln|Casuale|Al azar|Losuj|Rastgele|随机|ランダム|무작위",), same="fr|Roll\n") as tree:
            counts, _ = tree.findings()
            self.assertEqual(counts["identical"], 0)

    def test_page_text_outside_the_catalogue_is_caught(self):
        with Tree(script="label.textContent = 'Left in English';") as tree:
            self.assertEqual(len(tree.findings()[1]), 1)
        with Tree(html="<p>Left in English</p>") as tree:
            self.assertEqual(len(tree.findings()[1]), 1)
        with Tree(html='<input placeholder="Left in English">') as tree:
            self.assertEqual(len(tree.findings()[1]), 1)
        with Tree(script="el.innerHTML = `<b>Left in English</b>`;") as tree:
            self.assertEqual(len(tree.findings()[1]), 1)

    def test_plugin_text_outside_the_catalogue_is_caught_but_not_log_lines(self):
        with Tree(cpp='Notify("Left in English");') as tree:
            self.assertEqual(len(tree.findings()[1]), 1)
        with Tree(cpp='logger::info("arms set for {}", actor);') as tree:
            self.assertEqual(tree.findings()[1], [])
        with Tree(cpp='Notify("Left in English");', not_text="file|src/features/keepsakes/Thing.cpp\n") as tree:
            self.assertEqual(tree.findings()[1], [])

    def test_a_quote_inside_a_cpp_string_matches_its_catalogue_key(self):
        row = 'Say "Roll"|Dites « Roll »|Sag „Würfeln“|Di «Casuale»|Di «Al azar»|Powiedz „Losuj”|"Rastgele" de|说“随机”|「ランダム」と言う|「무작위」라고 말하기'
        with Tree(rows=(GOOD_ROW, row), cpp='Notify("Say \\"Roll\\"");', same="*|Roll\n") as tree:
            self.assertEqual(tree.findings()[1], [])

    def test_the_repository_passes(self):
        _, counts, bypass = coverage.run()
        self.assertEqual(sum(len(v) for c in counts.values() for v in c.values()), 0)
        self.assertEqual(bypass, [])


if __name__ == "__main__":
    unittest.main()
