"""DKS-28: the player's gold is counted from the inventory, never with CommonLib's Actor::GetGoldAmount. In the suite's
CommonLib, GetGoldAmount looks the gold form up through BGSDefaultObjectManager::GetObject(DefaultObjectID), which
indexes from the pointer held in objects[0] instead of from the array, and the game crashes on every call (the 13 Nov
suite self-test, step sealed-drop). Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
SRC = ROOT / "src"


def sources():
    for path in sorted(SRC.rglob("*")):
        if path.suffix in {".cpp", ".h", ".inc"}:
            # comments don't count
            yield path.relative_to(ROOT).as_posix(), re.sub(r"//[^\n]*", "", path.read_text(encoding="utf-8"))


def body(text, signature):
    """the body of the function whose signature matches the regex"""
    start = re.search(signature + r"[^{;]*\{", text)
    assert start, signature
    depth, i = 1, start.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
    return text[start.end():i - 1]


class Gold(unittest.TestCase):
    def test_nothing_calls_get_gold_amount(self):
        """GetGoldAmount crashes the game in this CommonLib: no source file calls it"""
        found = [path for path, text in sources() if re.search(r"\bGetGoldAmount\s*\(", text)]
        self.assertEqual(found, [])

    def test_nothing_asks_the_default_object_manager_for_gold(self):
        """the same broken lookup, called directly"""
        found = [path for path, text in sources() if re.search(r"DefaultObjectID::kGold\b", text)]
        self.assertEqual(found, [])

    def test_gold_is_summed_from_the_inventory(self):
        """util::Gold adds up the gold entries GetInventory finds, and only positive counts"""
        text = dict(sources())["src/features/keepsakes/Util.cpp"]
        gold = body(text, r"std::int32_t\s+Gold\s*\(\s*RE::Actor\s*\*")
        self.assertRegex(gold, r"GetInventory\(\s*\[\]\s*\(RE::TESBoundObject&\s*a_object\)\s*\{\s*return\s+a_object\.IsGold\(\);")
        self.assertIn("entry.first > 0", gold)
        self.assertIn("if (!a_actor) return 0;", gold)

    def test_belethors_advert_and_the_self_test_count_through_it(self):
        """the barter watch (Belethor's advert, DKS-20) and the sealed-drop step both read gold through util::Gold"""
        files = dict(sources())
        self.assertEqual(len(re.findall(r"util::Gold\(player\)", files["src/features/keepsakes/Letters.cpp"])), 2)
        self.assertRegex(files["src/features/keepsakes/SelfTest.cpp"], r"std::int32_t\s+Gold\(\)\s*\{\s*return\s+util::Gold\(Player\(\)\);\s*\}")


class LetterWriteRank(unittest.TestCase):
    def test_the_first_rank_is_asked_again_until_the_game_answers(self):
        """letter-write's first GetRelationshipRank went out in the frame the farmer was placed and was never asked
        again (13 Nov run): its wait asks again, as the wait after delivery does"""
        text = dict(sources())["src/features/keepsakes/SelfTest.cpp"]
        step = body(text, r"void\s+StepLetterWrite\s*\(")
        first = step[step.index("firstAsk"):step.index("WriteForTest")]
        self.assertRegex(first, r"AskRank\(RE::TESForm::LookupByID<RE::Actor>\(person\),\s*rank\)")
        self.assertIn("std::chrono::milliseconds(700)", first)


if __name__ == "__main__":
    unittest.main()
