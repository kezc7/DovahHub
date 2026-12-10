"""DKS-24 split Letters.cpp along its seams (LettersShared.h lists the files). These hold the split in place: every
function the letters had before it is still defined, exactly once, in the file for its seam; no file grows back into
the old one; and only the letters' own files reach their shared state."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"

# every function of Letters.cpp before the split, and the seam it lives in now
SEAMS = {
    "Letters.cpp": ["BuildFamily", "RegionHold", "Warranty", "Nazeem", "Belethor", "OnStory", "OnStoryEvent", "OnDeath", "ThaneLetter",
                    "OnStage", "OnBounty", "Daily", "Timer", "QueueThaneForTest", "ThaneForTest", "Report", "Register", "Install"],
    "LettersPeople.cpp": ["ReferenceOf", "ActorOf", "BeingOf", "CannotWrite", "People", "Met", "Friends", "Variant", "Rough", "From",
                          "PlayerName"],
    "LettersStore.cpp": ["Log", "Queue", "WriteWatch", "ReadWatch", "RegisterRecords"],
    "LettersPost.cpp": ["Courier", "GiveToCourier", "BooksInPack", "NameBooks", "TrySend", "HandOverForTest", "CheckBook"],
    "LettersReading.cpp": ["DateWords", "Read", "Items", "PeopleRows", "WasRead", "OpenForTest"],
    "LettersMailboxes.cpp": ["RegisterMailboxes", "InstallMailboxes"],  # DKS-70: only the migration that takes them down
    "LettersVisits.cpp": ["Visits", "EndVisitsOnLoad", "VisitNowForTest", "EndVisitForTest"],
    "LettersWriting.cpp": ["Carried", "TakeFromPlayer", "HoldKeyOf", "SetRank", "Writable", "WriteOptions", "WriteLetter", "DeliverOne",
                           "Deliver", "WriteForTest", "DeliverNowForTest", "AnswerForTest"],
}
MAX_LINES = 600


def sources() -> dict[str, str]:
    return {p.name: p.read_text(encoding="utf-8") for p in PLUGIN.glob("Letters*.cpp")}


def definitions(text: str, name: str) -> int:
    # a definition: the name, its parameters, and a body on the same line or the next (declarations end with ';')
    return len(re.findall(rf"^\s+[\w:<>,\s\*&]*?\b{name}\([^;{{]*\)\s*(const\s*)?(\r?\n\s*)?{{", text, re.M))


class LettersSplit(unittest.TestCase):
    def test_every_function_is_in_its_seam_once(self):
        files = sources()
        for seam, names in SEAMS.items():
            self.assertIn(seam, files)
            for name in names:
                where = {f: definitions(t, name) for f, t in files.items() if definitions(t, name)}
                self.assertEqual(where, {seam: 1}, name)

    def test_no_file_grows_back_into_the_old_one(self):
        for name, text in sources().items():
            self.assertLessEqual(text.count("\n"), MAX_LINES, f"{name} is past {MAX_LINES} lines: split it along another seam")

    def test_the_shared_state_stays_with_the_letters(self):
        for path in (ROOT / "src").rglob("*.cpp"):
            if "LettersShared.h" in path.read_text(encoding="utf-8"):
                self.assertTrue(path.name.startswith("Letters"), path)
        shared = (PLUGIN / "LettersShared.h").read_text(encoding="utf-8")
        for seam in SEAMS:
            self.assertIn(seam, shared, "LettersShared.h names every letters file")

    def test_the_page_requests_are_registered_once(self):
        text = "".join(sources().values())
        for request in ("writeOptions", "writeLetter"):
            self.assertEqual(text.count(f'hub::OnRequest("{request}"'), 1, request)
        self.assertEqual(text.count('hub::SetItems("letters"'), 1)


if __name__ == "__main__":
    unittest.main()
