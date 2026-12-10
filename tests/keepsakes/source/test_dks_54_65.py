"""DKS-54 to DKS-65: the player's list of improvements, checked in the source (the plugin can't load in a test without
Skyrim). Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"
CORE = ROOT / "src" / "features" / "keepsakes" / "core"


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


class Gates(unittest.TestCase):
    """What the player sees stays off until they have seen its mockup or render"""

    GATES = ("kPlacingHints", "kFootprint", "kHeightNudge", "kPosterHoldLine", "kPosterWeathering", "kInscriptionOnPlaque")

    def test_every_gate_is_named_once(self):
        gates = text("Gates.h", CORE)
        for gate in self.GATES:
            self.assertEqual(len(re.findall(r"inline constexpr bool " + gate + r" = (true|false);", gates)), 1, gate)

    def test_every_gate_is_used_where_its_change_is(self):
        uses = {
            "kPlacingHints": "Placement.cpp", "kFootprint": "Placement.cpp", "kHeightNudge": "Placement.cpp",
            "kPosterHoldLine": "Posters.cpp", "kPosterWeathering": "Posters.cpp", "kInscriptionOnPlaque": "Trophies.cpp",
        }
        for gate, where in uses.items():
            self.assertIn("gates::" + gate, text(where), gate)


class Placing(unittest.TestCase):
    """DKS-54"""

    def test_the_refused_reason_is_kept_and_said_through_the_hint_clock(self):
        source = text("Placement.cpp")
        tick = block(source, source.index("void Tick()"))
        self.assertIn("g_running->why = where ? std::string() : why;", tick)
        self.assertIn("wall::Hint(g_running->hint", tick)
        self.assertIn("wall::HintKey(why)", tick)

    def test_the_footprint_ghosts_go_with_the_preview(self):
        source = text("Placement.cpp")
        finish = block(source, source.index("void Finish(bool a_confirmed)"))
        self.assertIn("running.extras", finish)
        self.assertIn("SetDelete(true)", finish)
        tick = block(source, source.index("void Tick()"))
        self.assertIn("PlaceObjectAtMe(wanted[i].base, false)", tick)  # never persistent

    def test_a_standing_trophy_shows_its_pedestal(self):
        source = text("Trophies.cpp")
        begin = block(source, source.index("std::optional<std::string> BeginMount("))
        self.assertIn("session.extras.push_back(", begin)
        self.assertIn("kPedestalLarge : forms::kPedestalSmall", begin)


class Trophies(unittest.TestCase):
    """DKS-58, DKS-59"""

    def test_a_teammate_kill_reaches_the_rule(self):
        source = text("Trophies.cpp")
        death = sink(source, "TESDeathEvent")
        self.assertIn("IsPlayerTeammate()", death)
        self.assertIn("IsCommandedActor()", death)
        on_death = block(source, source.index("void OnDeath(RE::Actor* a_victim, RE::Actor* a_killer)"))
        # raised foes are refused before the credit rule, whoever killed them
        self.assertLess(on_death.index("kill.raised = Raised(a_victim);"), on_death.index("trophy::Credited(credit)"))
        self.assertIn("record.finisher = finisher;", on_death)

    def test_the_players_hits_are_counted_and_forgotten_with_the_save(self):
        source = text("Trophies.cpp")
        hit = sink(source, "TESHitEvent")
        self.assertIn("IsPlayerRef()", hit)
        self.assertIn('gamethread::Run("trophy hit"', hit)
        register = block(source, source.index("void Register()"))
        self.assertIn("g_hits.clear();", register)
        self.assertIn("g_dealt = -1;", register)
        self.assertIn("AddEventSink<RE::TESHitEvent>", text("Trophies.cpp"))

    def test_curation_requests_exist_and_redraw(self):
        source = text("Trophies.cpp")
        for request in ("trophyPin", "trophyHide", "trophyInscribe"):
            at = source.index('hub::OnRequest("' + request + '"')
            body = block(source, at)
            self.assertIn("gamethread::Run(", body, request)
            self.assertIn("hub::Refresh();", body, request)
        inscribe = block(source, source.index('hub::OnRequest("trophyInscribe"'))
        self.assertIn("trophy::CleanInscription(", inscribe)

    def test_the_tab_has_the_curation_data(self):
        items = block(text("Trophies.cpp"), text("Trophies.cpp").index("json::Value Items()"))
        for field in ('"pinned"', '"hidden"', '"superseded"', '"inscription"'):
            self.assertIn(field, items)
        self.assertIn("g_table.HallOfFame(true)", items)


class Letters(unittest.TestCase):
    """DKS-55, DKS-60, DKS-65"""

    def test_every_row_says_whom_it_is_with(self):
        source = text("LettersReading.cpp")
        items = block(source, source.index("json::Value Items()"))
        self.assertEqual(items.count("tag(item, thread);"), 3)  # sent, received, waiting
        self.assertIn('"replyTo"', items)
        self.assertIn('hub::SetPageExtras("letters", AddThreads);', text("Letters.cpp"))

    def test_reply_preselects_the_person(self):
        source = text("LettersWriting.cpp")
        options = block(source, source.index("std::optional<std::string> WriteOptions("))
        self.assertIn('a_payload["to"]', options)

    def test_a_care_package_travels_with_its_letter(self):
        source = text("LettersPost.cpp")
        self.assertIn("GiveToCourier(giftItem", source)
        self.assertIn("player->AddObjectToContainer(giftItem", source)
        writing = text("LettersWriting.cpp")
        deliver = block(writing, writing.index("void DeliverOne("))
        self.assertIn("mail::CarePackage(l.trigger, trade, rank, l.key)", deliver)
        self.assertLess(deliver.index('l.key = std::format("reply:{}", o->id);'), deliver.index("mail::CarePackage("))

    def test_the_mailbox_cue_is_gone_with_the_mailboxes(self):
        """DKS-70"""
        self.assertNotIn("kMailboxCue", text("Gates.h", CORE))
        self.assertNotIn("ShowWaiting", text("LettersPost.cpp"))


class Posters(unittest.TestCase):
    """DKS-56, DKS-61"""

    def test_found_inns_are_read_with_the_other_spots(self):
        source = text("PosterWalls.cpp")
        self.assertIn('"PosterSpots-found.json"', block(source, source.index("void LoadSpots()")))

    def test_inns_are_found_from_their_doors_only_for_holds_without_one(self):
        source = text("PosterWalls.cpp")
        find = block(source, source.index("void FindInns()"))
        self.assertIn('HasKeywordString("LocTypeInn")', find)
        self.assertIn("spots::HasInnSpot(g_spots, hold)", find)
        self.assertIn("IsInteriorCell()", find)
        self.assertIn("FindInns();", block(source, source.index("void Update(std::string_view a_why)")))

    def test_the_tab_can_mark_a_wall(self):
        source = text("PosterWalls.cpp")
        mark = block(source, source.index('hub::OnRequest("posterMark"'))
        self.assertIn('Mark("")', mark)
        self.assertIn("gamethread::On()", mark)

    def test_weathering_redraws_through_the_update(self):
        self.assertIn("posters::Age();", text("PosterWalls.cpp"))


class KeptPosters(unittest.TestCase):
    """DKS-57, 0.1.27"""

    def test_a_kept_poster_hangs_moves_and_comes_down_from_the_tab(self):
        source = text("PosterWalls.cpp")
        for request in ("posterHang", "posterTakeDown"):
            self.assertIn('hub::OnRequest("' + request + '"', source)
        begin = block(source, source.index("std::optional<std::string> BeginHangKept("))
        self.assertIn("trophies::OwnedHomeHere()", begin)
        self.assertIn("cosave::Kind::KeptPoster", begin)

    def test_activating_one_at_home_opens_its_card_and_never_tears_it_down(self):
        source = text("PosterWalls.cpp")
        tear = block(source, source.index("void TearDown(RE::TESObjectREFR* a_ref)"))
        self.assertLess(tear.index("cosave::Kind::KeptPoster"), tear.index("SpotByNumber("))

    def test_its_book_stays_its_own_while_it_hangs(self):
        source = text("PosterWalls.cpp")
        self.assertIn("for (const auto hung : g_keepsakes.Hung()) inUse.push_back(hung);", source)


class Shipped(unittest.TestCase):
    """0.1.27: what the player approved, switched on"""

    def test_no_mailbox_model_ships(self):
        """DKS-70: the mailbox and its envelope are gone"""
        models = (ROOT / "tools" / "keepsakes" / "blender" / "keepsake_models.py").read_text(encoding="utf-8")
        self.assertNotIn('"Mailbox"', models)
        self.assertNotIn("build_mailbox", models)
        self.assertIn('obj["pynNodeFlags"] = HIDDEN_FLAGS', models)

    def test_the_dpad_nudge_doesnt_cancel_through_favorites(self):
        source = text("Placement.cpp")
        menu = sink(source, "MenuOpenCloseEvent")
        self.assertIn("RE::FavoritesMenu::MENU_NAME", menu)
        self.assertIn("kHide", menu)
        self.assertLess(menu.index("FavoritesMenu"), menu.index("Cancel("))


if __name__ == "__main__":
    unittest.main()
