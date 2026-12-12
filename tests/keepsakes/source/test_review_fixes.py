"""DKS-39: what the pre-release review found, checked in the source (the plugin can't load in a test without Skyrim).
- Event sinks hand over to the suite pump before they read the placed table, the poster spots or an actor's effects.
- A save written while placing keeps the preview's reference (PRVW), and a stray preview is removed after the load.
- A mask or club hung as a trophy is held still each time its 3D loads; a trophy being moved comes down only when its
  new place is confirmed.
- Threads that draw pictures catch what they throw; a portrait finished after another save began loading isn't stored.
- The co-save refuses a record longer than Keepsakes ever writes.
Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"


def text(name):
    # comments don't count
    return re.sub(r"//[^\n]*", "", (PLUGIN / name).read_text(encoding="utf-8"))


def block(source, start):
    """the braces-balanced block that opens at the first '{' at or after start"""
    i = source.index("{", start)
    depth, j = 1, i + 1
    while depth:
        depth += {"{": 1, "}": -1}.get(source[j], 0)
        j += 1
    return source[i + 1:j - 1]


def sink(source, event):
    at = re.search(r"ProcessEvent\(const RE::" + event + r"\b", source)
    assert at, event
    return block(source, at.end())


def outside_jobs(body):
    """the body with every gamethread::Run/Later lambda taken out: what runs in the event itself"""
    out, i = "", 0
    for m in re.finditer(r"gamethread::(Run|Later)\(", body):
        if m.start() < i:
            continue
        out += body[i:m.start()]
        lam = body.index("{", body.index("]", m.end()))
        depth, j = 1, lam + 1
        while depth:
            depth += {"{": 1, "}": -1}.get(body[j], 0)
            j += 1
        i = j
    return out + body[i:]


class Sinks(unittest.TestCase):
    def test_loaded_sinks_read_nothing_before_the_pump(self):
        for name, event in (("PosterWalls.cpp", "TESCellFullyLoadedEvent"), ("PosterWalls.cpp", "TESObjectLoadedEvent"),
                            ("Trophies.cpp", "TESObjectLoadedEvent")):
            with self.subTest(f"{name} {event}"):
                body = sink(text(name), event)
                self.assertIn("gamethread::Run(", body)
                here = outside_jobs(body)
                for read in ("saves::Placed()", "SpotByNumber(", "Update(", "Dress", "LookupByID"):
                    self.assertNotIn(read, here)

    def test_object_loaded_sinks_hand_over_only_references_the_game_made(self):
        for name in ("PosterWalls.cpp", "Trophies.cpp"):
            with self.subTest(name):
                self.assertIn("cosave::IsMadeRef(a_event->formID)", outside_jobs(sink(text(name), "TESObjectLoadedEvent")))

    def test_a_death_off_the_game_thread_is_read_in_the_job(self):
        body = sink(text("Letters.cpp"), "TESDeathEvent")
        on = body.index("if (gamethread::On())")
        branch = block(body, on)
        rest = body[on + len(branch):]
        self.assertIn("BeingOf(dying)", branch)
        self.assertNotIn("BeingOf(dying)", rest)
        self.assertNotIn("IsPlayerTeammate", outside_jobs(rest))
        self.assertIn("BeingOf(actor)", rest)


class Preview(unittest.TestCase):
    def test_the_preview_a_save_kept_is_recorded_and_swept_after_the_load(self):
        source = text("Placement.cpp")
        register = block(source, source.index("void Register()"))
        self.assertIn("'PRVW'", source)
        self.assertIn("cosave::PreviewRecord::Write(ghost ? ghost->GetFormID() : 0)", register)
        self.assertIn("cosave::IsStrayPreview(saves::Placed(), id, ref && PreviewForm(ref), g_running.has_value())", register)
        self.assertIn("Remove(ref, ", register)
        preview = block(source, source.index("bool PreviewForm("))
        for form in ("kMailbox", "kTrophyPlaque", "kMaskMount", "kClubMount"):
            self.assertIn("forms::" + form, preview)
        main = text("Feature.cpp")  # DHUB-217: in place of main.cpp
        load = block(main, main.index("void Register("))
        self.assertLess(load.index("saves::Install();"), load.index("placement::Register();"))

    def test_every_preview_form_is_one_the_sweep_knows(self):
        """a new placing session with another preview form must be added to PreviewForm"""
        known = set(re.findall(r"forms::(k\w+)", block(text("Placement.cpp"), text("Placement.cpp").index("bool PreviewForm("))))
        for name in ("LettersMailboxes.cpp", "Trophies.cpp"):
            for line in re.findall(r"session\.preview = [^;]*;", text(name)):
                for form in re.findall(r"forms::(k\w+)", line):
                    self.assertIn(form, known, f"{name}: {line}")


class Trophies(unittest.TestCase):
    def test_a_hung_mask_or_club_is_held_still_each_time_it_loads(self):
        source = text("Trophies.cpp")
        hold = block(source, source.index("void HoldStill("))
        self.assertIn("RE::FormType::Armor", hold)
        self.assertIn("RE::FormType::Weapon", hold)
        self.assertIn("SetMotionType(RE::hkpMotion::MotionType::kFixed", hold)  # DHUB-217: CommonLibSSE-NG 8b032fa's name
        loaded = sink(source, "TESObjectLoadedEvent")
        self.assertRegex(loaded, r"cosave::Kind::Trophy\)\s*gamethread::Later\(\"trophy held still\", \[id\] \{ HoldStill\(")

    def test_a_moved_trophy_comes_down_only_when_its_new_place_is_confirmed(self):
        source = text("Trophies.cpp")
        begin = block(source, source.index("std::optional<std::string> BeginMount("))
        confirm = begin[begin.index("session.confirm"):begin.index("placement::Begin(")]
        self.assertIn('TakeDown(*moving, "moved")', confirm)
        self.assertEqual(begin.count("TakeDown("), 1)

    def test_the_fights_kept_stay_few(self):
        source = text("Trophies.cpp")
        self.assertRegex(source, r"if \(g_fights\.size\(\) >= kFightsKept\) std::erase_if\(g_fights")


class Threads(unittest.TestCase):
    def test_every_drawing_thread_catches_what_it_throws(self):
        for name in ("Posters.cpp", "PosterWalls.cpp"):
            source = text(name)
            for m in re.finditer(r"std::thread\(\[", source):
                body = block(source, source.index("]", m.end()))
                with self.subTest(name):
                    self.assertTrue(body.lstrip().startswith("try {"), body[:80])
                    self.assertIn("catch (", body)

    def test_a_portrait_from_the_last_save_is_not_stored(self):
        source = text("Posters.cpp")
        self.assertIn("save = g_save.load()", source)
        self.assertRegex(source, r"if \(save != g_save\.load\(\)\) \{[^}]*return;")
        register = block(source, source.index("void Register()"))
        self.assertIn("++g_save;", register)


class CoSave(unittest.TestCase):
    def test_a_record_longer_than_any_written_is_skipped_before_reading(self):
        # DHUB-217: DovahHub's co-save reads each record (src/FeatureHost.cpp); Keepsakes refuses one too large to be its own
        source = text("Saves.cpp")
        read = block(source, source.index("bool ReadRecord("))
        self.assertIn("if (a_bytes.size() > kLargestRecord)", read)
        self.assertIn("kLargestRecord = 256u << 20", text("Saves.h"))


if __name__ == "__main__":
    unittest.main()
