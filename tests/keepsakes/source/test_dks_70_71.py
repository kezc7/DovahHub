"""DKS-70 (no mailboxes: every letter by courier) and DKS-71 (who writes, and about what), checked in the source (the
plugin can't load in a test without Skyrim). Run from the repository root: python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"
CORE = ROOT / "src" / "features" / "keepsakes" / "core"
PAGE = ROOT / "web" / "modules" / "keepsakes"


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


class NoMailboxes(unittest.TestCase):
    """DKS-70"""

    def test_an_older_saves_mailboxes_come_down_after_it_loads(self):
        source = text("LettersMailboxes.cpp")
        take = block(source, source.index("void TakeDownMailboxes()"))
        self.assertIn("p.kind == cosave::Kind::Mailbox", take)
        self.assertIn("placement::Remove(ref, ", take)
        self.assertIn("saves::Placed().Remove(p.id);", take)
        self.assertIn("PostSealed(", take)
        register = block(source, source.index("void RegisterMailboxes()"))
        self.assertIn("saves::OnLoaded(TakeDownMailboxes);", register)

    def test_the_old_record_is_read_and_never_written(self):
        source = text("LettersMailboxes.cpp")
        register = block(source, source.index("void RegisterMailboxes()"))
        self.assertIn("saves::Register({ kMailboxRecord, kMailboxVersion, {},", register)
        self.assertIn("'MLBX'", source)
        saves = text("Saves.cpp")
        self.assertIn("if (!section.write) continue;", saves)

    def test_the_mailbox_form_stays_without_a_model(self):
        """an older save's placed mailboxes resolve through it, so they can be taken down"""
        self.assertIn("kMailbox = 0x806", text("Forms.h", CORE))
        esp = (ROOT / "tools" / "keepsakes" / "esp" / "make_yaml.py").read_text(encoding="utf-8")
        line = next(l for l in esp.splitlines() if '"DKS_Mailbox"' in l)
        self.assertNotIn("model(", line)
        self.assertIn("ESP_VERSION = 6", esp)
        self.assertIn("kExpectedEspVersion = 6", text("Forms.h", CORE))

    def test_sealing_sends_with_the_courier(self):
        source = text("LettersWriting.cpp")
        write = block(source, source.index("std::optional<std::string> WriteLetter("))
        self.assertIn("g_outbox.Send(", write)
        self.assertNotIn("SealInPack", source)
        self.assertIn('"Your letter to {0} is on its way."', write)

    def test_every_waiting_letter_goes_by_courier(self):
        post = text("LettersPost.cpp")
        self.assertIn("void TrySend() { SendOne(); }", post)
        self.assertNotIn("home mailbox", post)
        self.assertNotIn("CollectMail", post)
        self.assertNotIn("UpdateMailboxes", text("Letters.cpp"))
        self.assertNotIn("DialogueMenu", text("Letters.cpp"))  # the innkeeper no longer takes letters

    def test_nothing_stays_sealed_so_nothing_can_be_torn_up(self):
        """DKS-70: the plugin never seals a letter now (it sends it), and an older save's sealed letters are posted on load"""
        for name in ("Letters.cpp", "LettersWriting.cpp", "LettersReading.cpp", "LettersShared.h"):
            source = text(name)
            self.assertNotIn("tearUp", source, name)
            self.assertNotIn("TearUp", source, name)
            self.assertNotIn("Tear it up", source, name)
        for name in ("LettersWriting.cpp", "LettersPost.cpp", "Letters.cpp"):
            self.assertNotIn("g_outbox.Seal(", text(name), name)
        self.assertIn("g_outbox.Retired(", text("LettersPost.cpp"))  # an old copy of a torn-up letter is still thrown away

    def test_the_innkeeper_and_the_mailbox_said_nothing_left(self):
        catalogue = (ROOT / "tools" / "keepsakes" / "localization" / "catalog.txt").read_text(encoding="utf-8")
        keys = {l.split("|", 1)[0] for l in catalogue.splitlines() if "|" in l and not l.startswith("#")}
        for gone in ("{0} takes your letters for the courier.", "Your letters are posted.", "You have no letters to post.", "Tear it up"):
            self.assertNotIn(gone, keys)

    def test_the_tab_has_no_mailbox(self):
        for name in ("index.html", "keepsakes.js"):
            source = (PAGE / name).read_text(encoding="utf-8")
            self.assertNotIn("mailbox-hang", source, name)
            self.assertNotIn("hangMailbox", source, name)

    def test_no_mailbox_words_left_in_the_catalogue(self):
        """Skald's Mail's own mailbox is the one exception"""
        catalogue = (ROOT / "tools" / "keepsakes" / "localization" / "catalog.txt").read_text(encoding="utf-8")
        keys = [l.split("|", 1)[0] for l in catalogue.splitlines() if "|" in l and not l.startswith("#")]
        left = [k for k in keys if "mailbox" in k.lower() and "Skald's Mail" not in k]
        self.assertEqual(left, [])


class WhoWrites(unittest.TestCase):
    """DKS-71"""

    def test_every_news_letter_picks_its_writers_across_the_hold(self):
        letters = text("Letters.cpp")
        story = block(letters, letters.index("void OnStory("))
        self.assertNotIn("Friends(", story)
        self.assertIn('Writers(2, 1, "married:" + subjectId, subjectId)', story)
        self.assertIn('Writers(1, 1, "adopted:" + subjectId)', story)
        self.assertIn('Writers(1, 0, a_event["key"].AsString(), {}, holdKey)', story)
        self.assertNotIn("Friends(", block(letters, letters.index("void OnBounty(")))
        people = text("LettersPeople.cpp")
        self.assertIn("mail::PickWriters(candidates, g_mail.All(), util::Now(), a_count, a_seed)",
                      block(people, people.index("std::vector<json::Value> Writers(")))

    def test_only_milestones_worth_a_letter_are_written(self):
        letters = text("Letters.cpp")
        story = block(letters, letters.index("void OnStory("))
        milestone = story[story.index('kind == "milestone"'):]
        self.assertLess(milestone.index("mail::MilestoneLine("), milestone.index("RegionHold("))

    def test_a_writer_writes_once_a_week_answers_aside(self):
        store = text("LettersStore.cpp")
        queue = block(store, store.index("void Queue("))
        self.assertIn("mail::Capped(a_letter) && mail::OverWeeklyCap(g_mail.All(), a_letter.from, util::Now())", queue)
        self.assertLess(queue.index("OverWeeklyCap"), queue.index("g_mail.Queue("))
        writers = text("Writers.cpp", CORE)
        self.assertIn("!IsAnswer(a_letter.trigger)", writers)

    def test_waiting_letters_the_rules_would_never_send_are_dropped_on_load(self):
        letters = text("Letters.cpp")
        self.assertIn("mail::Unsendable(g_mail.All())", block(letters, letters.index("void DropUnsendable()")))
        install = block(letters, letters.index("saves::OnLoaded([]"))
        self.assertIn("DropUnsendable();", install)

    def test_a_milestone_letter_says_its_own_words(self):
        source = text("LetterText.cpp", CORE)
        compose = block(source, source.index("Text Compose("))
        self.assertIn("MilestoneLine(a_letter.key)", compose)
        self.assertIn("MilestoneLines()", block(source, source.index("std::vector<std::string_view> AllKeys()")))


if __name__ == "__main__":
    unittest.main()
