"""DKS-46 to DKS-52: fixes to 0.1.24, checked in the source (the plugin can't load in a test without Skyrim).
Run from the repository root: python -m unittest discover -s tests/source"""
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


def sink(source, event):
    at = re.search(r"ProcessEvent\((const )?RE::" + event + r"\b", source)
    assert at, event
    return block(source, at.end())


class Placing(unittest.TestCase):
    """DKS-46"""

    def test_another_save_loading_forgets_the_session_without_its_callbacks(self):
        source = text("Placement.cpp")
        register = block(source, source.index("void Register()"))
        forget = block(register, register.index("saves::OnForget("))
        self.assertIn("g_running.reset();", forget)
        self.assertIn("g_active = false;", forget)
        self.assertNotIn("Finish(", forget)
        self.assertNotIn("Cancel(", forget)

    def test_our_objects_do_not_answer_while_placing(self):
        body = sink(text("Placement.cpp"), "TESActivateEvent")
        guard = body.index("if (g_active)")
        self.assertLess(guard, body.index("gamethread::Run(\"activated\""))
        self.assertIn("return RE::BSEventNotifyControl::kContinue;", block(body, guard))

    def test_the_input_sink_checks_the_user_events(self):
        body = sink(text("Placement.cpp"), "InputEvent")
        self.assertIn("if (!names) return", body)


class Trophies(unittest.TestCase):
    """DKS-47"""

    def test_a_held_trophy_goes_back_to_where_it_was_hung(self):
        source = text("Trophies.cpp")
        hold = block(source, source.index("void HoldStill("))
        self.assertLess(hold.index("MotionType::kFixed"), hold.index("SetPosition(hung)"))
        self.assertIn("saves::Placed().FindRef(a_ref->GetFormID())", hold)
        self.assertIn("placed->heading", hold)

    def test_trophies_loaded_before_the_records_are_set_up_when_the_save_has_loaded(self):
        source = text("Trophies.cpp")
        register = block(source, source.index("void Register()"))
        loaded = block(register, register.index("saves::OnLoaded("))
        for call in ("SizePlaque(plaque, r.family)", "DressPlaque(plaque)", "HoldStill(piece)"):
            self.assertIn(call, loaded)

    def test_raised_foes_earn_nothing_and_legendary_is_the_games_keyword(self):
        source = text("Trophies.cpp")
        death = block(source, source.index("void OnDeath("))
        self.assertIn("kill.raised = Raised(a_victim);", death)
        self.assertLess(death.index("kill.raised"), death.index("g_table.Judge(kill)"))
        legendary = block(source, source.index("bool Legendary("))
        self.assertIn('LookupForm<RE::BGSKeyword>(0x00CD59, "Dawnguard.esm")', legendary)
        self.assertIn("ExtraLeveledCreature", legendary)
        raised = block(source, source.index("bool Raised("))
        for fact in ("IsSummoned()", "IsCommandedActor()", "kReanimate"):
            self.assertIn(fact, raised)

    def test_a_failed_mount_redraws_the_tab(self):
        source = text("Trophies.cpp")
        mount = block(source, source.index("void Mount("))
        self.assertEqual(mount.count('util::Notify("The trophy couldn\'t be hung here.");\n                hub::Refresh();'), 2)

    def test_heraldry_messages_are_handled_on_the_game_thread(self):
        source = text("Trophies.cpp")
        heraldry = block(source, source.index("void TextureReady(std::string a_json)\n"))  # DHUB-217: both ways in land here
        self.assertLess(heraldry.index("gamethread::Run("), heraldry.index("DressPlaque("))


class WhoWrites(unittest.TestCase):
    """DKS-48"""

    def test_vampires_are_read_apart_from_ghosts_and_the_keywords_once(self):
        source = text("LettersPeople.cpp")
        being = block(source, source.index("mail::Being BeingOf("))
        self.assertIn("0x0A82BB", being)
        self.assertIn("b.vampire = has(kVampire);", being)
        self.assertIn("b.ghost = has(kGhost);", being)
        self.assertIn("static std::array<RE::BGSKeyword*, kCount> keywords", being)
        self.assertNotIn("LookupForm<RE::BGSKeyword>(a_keyword", being)

    def test_holds_are_compared_by_key(self):
        people = text("LettersPeople.cpp")
        self.assertIn('HoldKeyOf(p["hold"].AsString()) != a_hold', block(people, people.index("std::vector<json::Value> Friends(")))
        self.assertIn('HoldKeyOf(p["hold"].AsString()) != a_hold', block(people, people.index("std::vector<json::Value> Writers(")))
        letters = text("Letters.cpp")
        self.assertIn("{}, a_change.hold)", block(letters, letters.index("void OnBounty(")))  # DKS-71: Writers, by hold key
        story = block(letters, letters.index("void OnStory("))
        self.assertIn("{}, holdKey)", story)
        self.assertNotIn('p["hold"].AsString() != hold', story)
        writing = text("LettersWriting.cpp")
        self.assertIn("GetFormArray<RE::BGSLocation>()", block(writing, writing.index("std::string HoldKeyOf(")))

    def test_every_page_of_people_is_read(self):
        source = text("LettersPeople.cpp")
        met = block(source, source.index("std::vector<json::Value> Met()"))
        self.assertIn("GetPeopleJson(kPage, page * kPage)", met)
        self.assertIn('["total"]', met)

    def test_reach_crosses_exterior_cell_borders(self):
        people = text("LettersPeople.cpp")
        near = block(people, people.index("bool Near("))
        self.assertIn("GetWorldspace()", near)
        writing = text("LettersWriting.cpp")
        self.assertIn("tes->ForEachReferenceInRange(player, kDeskReach", block(writing, writing.index("bool AtDesk(")))

    def test_the_family_away_write_only_while_they_can_and_children_without_a_spouse(self):
        source = text("Letters.cpp")
        daily = block(source, source.index("void Daily()"))
        self.assertIn("CannotWrite(g_watch.spouse).empty()", daily)
        self.assertIn("CannotWrite(child).empty()", daily)
        self.assertNotIn("IsDead()", daily[:daily.index("Met()")])
        self.assertNotIn("if (!g_watch.spouse.empty()) {", daily)
        self.assertIn("Near(m.actor, player, 3000.0f)", daily)


class Mail(unittest.TestCase):
    """DKS-49"""

    def test_a_letter_is_paid_for_only_once_it_is_sent(self):
        """DKS-70: sealing sends it with the courier"""
        source = text("LettersWriting.cpp")
        write = block(source, source.index("std::optional<std::string> WriteLetter("))
        send = write.index("g_outbox.Send(std::move(o), util::Now(), days)")
        self.assertLess(send, write.index("TakeFromPlayer(kPaper, 1)"))
        self.assertLess(send, write.index("TakeFromPlayer(kGold, cost)"))

    def test_a_visit_redraws_the_tab(self):
        source = text("LettersVisits.cpp")
        visits = block(source, source.index("void Visits("))
        self.assertIn("if (changed) hub::Refresh();", visits)


class Posters(unittest.TestCase):
    """DKS-51"""

    def test_the_keepsake_picture_is_written_whole_then_the_tab_drawn_again(self):
        source = text("PosterWalls.cpp")
        picture = block(source, source.index("void WritePicture("))
        self.assertLess(picture.index('path.string() + ".tmp"'), picture.index("std::filesystem::rename(tmp, path, ec)"))
        self.assertLess(picture.index("std::filesystem::rename(tmp, path, ec)"), picture.index("hub::Refresh()"))
        self.assertNotIn("std::ofstream out(path,", picture)

    def test_torn_remains_give_nothing(self):
        source = text("PosterWalls.cpp")
        tear = block(source, source.index("void TearDown("))
        torn = block(tear, tear.index("if (placed->kind == cosave::Kind::PosterTorn)"))
        self.assertIn("return;", torn)
        for given in ("AddObjectToContainer", "AddLibraryEntry", "AddStoryEvent", "ModCrimeGold", "g_keepsakes.Put"):
            self.assertNotIn(given, torn)
        self.assertLess(tear.index("cosave::Kind::PosterTorn"), tear.index("SeenByGuard()"))

    def test_a_kept_posters_heading_agrees_with_the_player(self):
        source = text("PosterWalls.cpp")
        self.assertIn("bounty::Heading(k.tier, PlayerFemale())", source)
        self.assertNotIn("bounty::Heading(k.tier)", source)

    def test_cleanup_leaves_the_file_being_written(self):
        source = text("Textures.cpp")
        cleanup = block(source, source.index("void Cleanup()"))
        self.assertIn('slot.wanted + ".tmp"', cleanup)


class Core(unittest.TestCase):
    """DKS-52"""

    def test_after_takes_the_save_before_it_waits(self):
        source = text("GameThread.cpp")
        after = block(source, source.index("void After("))
        self.assertIn("run = ThisSave(std::move(a_run))", after)
        # DHUB-217: the wait is DovahHub's shared timer; the save is still taken in the capture, before it
        self.assertLess(after.index("ThisSave("), after.index("DovahGameThread::Post("))
        self.assertIn("DovahHub::Timer::Shared().After(a_delay, ", after)
        self.assertNotIn("sleep_for(", after)

    def test_delayed_jobs_use_after_and_the_notice_waits_no_more_once_shown(self):
        hub = text("Hub.cpp")
        install = block(hub, hub.index("void Install()"))
        self.assertIn('gamethread::After(std::chrono::seconds(5), "DovahHub absent notice"', install)
        self.assertIn("if (Available() || shown) return;", install)
        self.assertNotIn("std::thread(", install)
        notice = text("Notice.cpp")
        look = block(notice, notice.index("void LookAt("))
        self.assertIn('gamethread::After(std::chrono::seconds(5), "notice look away"', look)
        self.assertNotIn("std::thread(", look)

    def test_xmake_falls_back_to_the_release_version_file(self):
        # DHUB-217: built into DovahHub, Keepsakes' own version (its API's) is set in DovahHub's xmake.lua
        lua = (ROOT / "xmake.lua").read_text(encoding="utf-8")
        self.assertNotIn("or '0.1.18'", lua)
        self.assertIn("local keepsakes_version = { major = 0, minor = 2, patch = 0 }", lua)


if __name__ == "__main__":
    unittest.main()
