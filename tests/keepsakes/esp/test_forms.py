"""The plugin's form IDs agree between tools/keepsakes/esp/make_yaml.py (which writes the YAML) and src/features/keepsakes/core/Forms.h (which the
DLL looks them up by), and the committed YAML is what the generator writes.

Run from the repository root:  python -m unittest discover -s tests/esp
"""
import importlib.util
import re
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("make_yaml", ROOT / "tools/keepsakes/esp/make_yaml.py")
make_yaml = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(make_yaml)
FORMS = (ROOT / "src/features/keepsakes/core/Forms.h").read_text(encoding="utf-8")


def constant(name):
    match = re.search(rf"\b{name}\s*=\s*(0x[0-9A-Fa-f]+|\d+)\s*;", FORMS)
    assert match, f"{name} is not in Forms.h"
    return int(match.group(1), 0)


class Forms(unittest.TestCase):
    def test_ids_agree(self):
        self.assertEqual(constant("kEspVersion"), make_yaml.GLOB_VERSION)
        self.assertEqual(constant("kTrophyPlaque"), make_yaml.ACTI_PLAQUE)
        self.assertEqual(constant("kPoster"), make_yaml.ACTI_POSTER)
        self.assertEqual(constant("kPosterTorn"), make_yaml.ACTI_POSTER_TORN)
        self.assertEqual(constant("kMaskMount"), make_yaml.STAT_MASK_MOUNT)
        self.assertEqual(constant("kClubMount"), make_yaml.STAT_CLUB_MOUNT)
        self.assertEqual(constant("kPedestalSmall"), make_yaml.STAT_PEDESTAL_SMALL)
        self.assertEqual(constant("kPedestalLarge"), make_yaml.STAT_PEDESTAL_LARGE)
        self.assertEqual(constant("kLetterFirst"), make_yaml.BOOK_LETTER_FIRST)
        self.assertEqual(constant("kLetterCount"), make_yaml.LETTER_COUNT)
        self.assertEqual(constant("kPosterKeepsakeFirst"), make_yaml.BOOK_POSTER_FIRST)
        self.assertEqual(constant("kPosterKeepsakeCount"), make_yaml.POSTER_COUNT)
        self.assertEqual(constant("kMailbox"), make_yaml.ACTI_MAILBOX)
        self.assertEqual(constant("kGuestQuest"), make_yaml.QUST_GUESTS)
        self.assertEqual(constant("kGuestSlots"), make_yaml.GUEST_SLOTS)
        self.assertEqual(constant("kSealedFirst"), make_yaml.BOOK_SEALED_FIRST)
        self.assertEqual(constant("kSealedCount"), make_yaml.SEALED_COUNT)
        self.assertEqual(constant("kExpectedEspVersion"), make_yaml.ESP_VERSION)

    def test_ids_fit_a_light_plugin_and_never_overlap(self):
        ids = [local for _, _, local, _ in make_yaml.RECORDS]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertTrue(all(0x800 <= i <= 0xFFF for i in ids))

    def test_the_committed_yaml_is_what_the_generator_writes(self):
        committed = ROOT / "esp/DovahHubKeepsakes"
        with tempfile.TemporaryDirectory() as tmp:
            saved = make_yaml.ROOT
            make_yaml.ROOT = str(Path(tmp) / "DovahHubKeepsakes")
            try:
                make_yaml.main()
            finally:
                make_yaml.ROOT = saved
            fresh = Path(tmp) / "DovahHubKeepsakes"
            names = sorted(p.relative_to(fresh).as_posix() for p in fresh.rglob("*") if p.is_file())
            self.assertEqual(names, sorted(p.relative_to(committed).as_posix() for p in committed.rglob("*") if p.is_file()))
            for name in names:
                a = (fresh / name).read_text(encoding="utf-8").replace("\r\n", "\n")
                b = (committed / name).read_text(encoding="utf-8").replace("\r\n", "\n")
                self.assertEqual(a, b, name)

    def test_every_name_the_player_sees_is_a_catalogue_key_and_no_activate_text_is_set(self):
        keys = {line.split("|")[0] for line in (ROOT / "tools/keepsakes/localization/catalog.txt").read_text(encoding="utf-8").splitlines()
                if line and not line.startswith("#")}
        for _, editor_id, _, body in make_yaml.RECORDS:
            for value in re.findall(r"Name:\n  TargetLanguage: English\n  Value: (.+)", body):
                self.assertIn(value, keys, f"{editor_id}: {value}")
            self.assertNotIn("ActivateTextOverride", body, editor_id)  # the DLL can't translate it; the game's own verb shows
            for text in re.findall(r"BookText:\n  TargetLanguage: English\n  Value: (.+)", body):
                self.assertIsNone(re.search(r"[A-Za-z]{2,}(?![^<]*>)", text), f"{editor_id}: words on the page: {text}")

    def test_only_our_meshes_or_the_games_letter_by_path(self):
        # the game's own meshes, by path: the courier's letter, and Hearthfire's two trophy pedestals (DKS-44)
        games = {r"Clutter\Books\Note01.nif", r"_BYOH\Architecture\BYOHHouse\BYOHBYOHTrophyPedistal01.nif",
                 r"_BYOH\Architecture\BYOHHouse\BYOHBYOHTrophyPedistal02.nif"}
        for _, editor_id, _, body in make_yaml.RECORDS:
            for path in re.findall(r"File: (.+)", body):
                self.assertTrue(path.startswith("DovahHubKeepsakes\\") or path in games, f"{editor_id}: {path}")

    def test_every_readable_keepsake_has_the_vanilla_note_inventory_art(self):
        # MODL is only the dropped/world mesh. BookMenu needs INAM before our menu-open sink can redirect reading.
        # Skyrim.esm's WERoad08CourierLetter and BQ01BountyLetter both use HighPolyNote [STAT:00097788].
        books = [body for folder, _, _, body in make_yaml.RECORDS if folder == "Books"]
        self.assertEqual(len(books), make_yaml.LETTER_COUNT + make_yaml.POSTER_COUNT + make_yaml.SEALED_COUNT)  # 112 (DKS-24)
        for body in books:
            with self.subTest(editor_id=re.search(r"EditorID: (.+)", body)[1]):
                self.assertRegex(body, r"(?m)^InventoryArt: 097788:Skyrim\.esm$")


if __name__ == "__main__":
    unittest.main()
