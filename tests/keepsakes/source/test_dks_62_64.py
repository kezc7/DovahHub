"""DKS-62 to DKS-64: portraits, charters and the writing box, checked in the source (the plugin can't load in a test
without Skyrim). Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"


def text(name, folder=PLUGIN):
    # comments don't count
    return re.sub(r"//[^\n]*", "", (folder / name).read_text(encoding="utf-8"))


def block(source, start):
    """the braces-balanced block that opens at the first '{' at or after start"""
    i = source.index("{", start)
    depth, j = 1, i + 1
    while depth:
        depth += {"{": 1, "}": -1}.get(source[j], 0)
        j += 1
    return source[i + 1:j - 1]


class Frames(unittest.TestCase):
    def test_the_tab_has_its_page_and_requests(self):
        hub = text("Hub.cpp")
        self.assertIn('{ "trophies", "posters", "letters", "walls" }', hub)
        self.assertIn('features.Set("walls"', hub)
        frames = text("Frames.cpp")
        for request in ("portraitOptions", "portraitOrder", "writingBoxPlace", "frameHang", "frameTakeDown"):
            self.assertIn('hub::OnRequest("' + request + '"', frames, request)
        self.assertIn('hub::SetItems("walls", Items);', frames)

    def test_the_plugin_registers_and_installs_them(self):
        main = text("Feature.cpp")  # DHUB-217: in place of main.cpp
        self.assertIn("walls::Register();", main)
        self.assertIn("walls::Install();", main)

    def test_a_portrait_is_inked_off_the_game_thread_and_paid_for_on_it(self):
        frames = text("Frames.cpp")
        order = block(frames, frames.index("std::optional<std::string> PortraitOrder("))
        thread = order.index("std::thread(")
        self.assertLess(thread, order.index("poster::InkFaceAt("))
        ran = order.index('gamethread::Run("portrait ordered"')
        self.assertLess(ran, order.index("player->RemoveItem(gold, frames::kPortraitCost"))

    def test_a_portrait_order_finishes_only_in_the_save_that_started_it(self):
        frames = text("Frames.cpp")
        order = block(frames, frames.index("std::optional<std::string> PortraitOrder("))
        worker = order.index("std::thread(")
        self.assertLess(order.index("const auto generation = gamethread::SaveGeneration();"), worker)
        self.assertRegex(order[worker:], r"^std::thread\(\[[^\]]*\bgeneration\]")
        post = order.index('gamethread::Run("portrait ordered"', worker)
        self.assertRegex(order[post:], r"^gamethread::Run\([^\[]*\[[^\]]*\bgeneration\]")
        finish = block(order, post)
        guard = "if (generation != gamethread::SaveGeneration())"
        self.assertTrue(finish.lstrip().startswith(guard))
        self.assertIn("return;", block(finish, finish.index(guard)))
        self.assertIn("g_table.AddPortrait(", finish)

    def test_a_charter_comes_with_the_jarls_and_the_stewards_letters(self):
        post = text("LettersPost.cpp")
        self.assertLess(post.index("g_mail.MarkSent(letter->id, *book, now);"), post.index("walls::OnLetterSent(*letter);"))
        frames = text("Frames.cpp")
        sent = block(frames, frames.index("void OnLetterSent("))
        self.assertIn("mail::Trigger::Thane", sent)
        self.assertIn("mail::Trigger::BoughtHome", sent)
        self.assertIn("c.key = a_letter.key;", sent)  # one charter a letter

    def test_the_writing_box_is_a_desk_and_stands_on_a_top(self):
        writing = text("LettersWriting.cpp")
        desk = block(writing, writing.index("bool AtDesk()"))
        self.assertIn("forms::kWritingBox", desk)
        frames = text("Frames.cpp")
        place = block(frames, frames.index("std::optional<std::string> PlaceWritingBox("))
        self.assertIn("session.rules.surface = true;", place)
        placement = text("Placement.cpp")
        self.assertIn("if (a_rules.surface) return wall::OnSurface(", placement)

    def test_a_failed_writing_box_placement_preserves_gold_and_the_existing_box(self):
        frames = text("Frames.cpp")
        place = block(frames, frames.index("std::optional<std::string> PlaceWritingBox("))
        confirm = block(place, place.index("session.confirm ="))
        check_gold = confirm.index("if (!moving && (!player || !gold || util::Gold(player) < kWritingBoxCost))")
        spawn = confirm.index('placement::Place(base, a_where, "writing box")')
        failure = confirm.index("if (!ref)", spawn)
        saved = confirm.index("box.placed = saves::Placed().Add(")
        self.assertLess(check_gold, spawn)
        self.assertIn("return;", block(confirm, check_gold))
        self.assertIn("return;", block(confirm, failure))
        self.assertLess(failure, confirm.index("g_table.BoxFor("))
        self.assertLess(failure, saved)
        self.assertEqual(confirm.count("box.placed ="), 1)
        moving = confirm.index("if (moving)", saved)
        move = block(confirm, moving)
        self.assertIn("RefOf(oldPlaced)", move)
        self.assertIn("placement::Remove(old,", move)
        self.assertIn("saves::Placed().Remove(oldPlaced);", move)
        self.assertIn("player->RemoveItem(gold, kWritingBoxCost", block(confirm, confirm.index("else", moving)))

    def test_every_preview_a_save_can_keep_is_swept_after_a_load(self):
        placement = text("Placement.cpp")
        preview = block(placement, placement.index("bool PreviewForm("))
        for form in ("kPoster", "kPictureFrame", "kCharterFrame", "kWritingBox"):
            self.assertIn("forms::" + form, preview, form)

    def test_the_esp_and_the_models_carry_the_three_forms(self):
        yaml = (ROOT / "tools" / "keepsakes" / "esp" / "make_yaml.py").read_text(encoding="utf-8")
        for name in ("DKS_PictureFrame", "DKS_CharterFrame", "DKS_WritingBox"):
            self.assertIn('"' + name + '"', yaml)
        models = (ROOT / "tools" / "keepsakes" / "blender" / "keepsake_models.py").read_text(encoding="utf-8")
        for name in ("PictureFrame", "CharterFrame", "WritingBox"):
            self.assertIn('("' + name + '", build_', models)


class HorsePortraits(unittest.TestCase):
    """DKS-68: DovahStable's horses, through its public API only"""

    def test_horses_come_only_from_dovahstables_api_and_only_when_it_is_there(self):
        frames = text("Frames.cpp")
        add = block(frames, frames.index("void AddHorses("))
        self.assertTrue(add.lstrip().startswith("if (!g_stable || !StableSharesPictures()) return;"))
        self.assertIn("g_stable->GetHorsesJson()", add)
        self.assertIn('"horse:" + uuid', add)
        self.assertIn('h["state"].AsString() == "Dead"', add)
        self.assertIn("g_stable = DOVAHSTABLE_API::RequestApi();", frames)

    def test_the_picture_call_is_used_only_from_a_dovahstable_that_serves_it(self):
        frames = text("Frames.cpp")
        shares = block(frames, frames.index("bool StableSharesPictures()"))
        self.assertIn("g_stable->hostVersionNumber >= DOVAHSTABLE_API::kHostWithHorsePicture", shares)
        picture = block(frames, frames.index("std::string HorsePicture("))
        self.assertTrue(picture.lstrip().startswith("if (!StableSharesPictures()) return {};"))
        self.assertLess(picture.index("if (!StableSharesPictures())"), picture.index("g_stable->GetHorsePictureJson("))
        self.assertIn('(*picture)["current"].AsBool()', picture)  # an out-of-date picture isn't painted from
        self.assertEqual(frames.count("GetHorsePictureJson("), 1)

    def test_dovahstables_own_files_are_never_read(self):
        for name in ("Frames.cpp",):
            source = (PLUGIN / name).read_text(encoding="utf-8")
            self.assertNotIn("portraits.txt", source)
            self.assertNotIn("stable/captures", source)
            self.assertNotIn("stable\captures", source)

    def test_no_needs_an_update_line_horses_named_as_horses(self):
        frames = text("Frames.cpp")
        self.assertNotIn("needs an update", frames)
        options = block(frames, frames.index("std::optional<std::string> PortraitOptions("))
        self.assertIn('Format("{0}, your horse"', options)


if __name__ == "__main__":
    unittest.main()
