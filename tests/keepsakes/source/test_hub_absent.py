"""DKS-30: Keepsakes without DovahHub (the suite's rule "two Hub add-ons", 16 Nov). It loads, keeps what needs no
screen, never reaches through a missing DovahHub, and says once in the log and the game which parts need DovahHub.
Checked in the source: the plugin can't load in a test without Skyrim. Run from the repository root:
python -m unittest discover -s tests/source"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PLUGIN = ROOT / "src" / "features" / "keepsakes"


def text(path):
    # comments don't count
    return re.sub(r"//[^\n]*", "", path.read_text(encoding="utf-8"))


def body(source, signature):
    """the body of the first function whose signature matches the regex"""
    start = re.search(signature + r"[^{;]*\{", source)
    assert start, signature
    depth, i = 1, start.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(source[i], 0)
        i += 1
    return source[start.end():i - 1]


class HubAbsent(unittest.TestCase):
    def test_install_says_why_on_both_paths(self):
        """DovahHub missing, or DovahHub refusing the module: the log gives the reason and the lists either way"""
        install = body(text(PLUGIN / "Hub.cpp"), r"void\s+Install\s*\(\s*\)")
        missing = install[install.index("if (!g_hub) {"):]
        missing = missing[:missing.index("return;")]
        self.assertIn("hublink::AbsentLog(g_link)", missing)
        self.assertRegex(install, r"if \(!g_module\) logger::warn\(\"\{\} \(\{\}\)\", hublink::AbsentLog\(g_link\)")

    def test_the_one_time_message_is_set_up_before_dovahhub_is_looked_for(self):
        """registered before the early return for a missing DovahHub, shown once, after a save loads"""
        install = body(text(PLUGIN / "Hub.cpp"), r"void\s+Install\s*\(\s*\)")
        notice = install.index("util::Notify(hublink::kAbsentNotice)")
        self.assertLess(notice, install.index("DovahHub_RequestApi(DOVAHHUB_API::kApiVersion1)"))  # DHUB-217: in-process
        before = install[:notice]
        self.assertIn("saves::OnLoaded(", before)
        self.assertIn("static hublink::Once told;", before)
        self.assertIn("if (Available() || !told.Take()) return;", before)

    def test_nothing_the_player_does_fails_silently(self):
        """hub::Open (a poster keepsake read, a trophy activated, a letter without the native reader) tells the player
        when there's no tab to open"""
        source = text(PLUGIN / "Hub.cpp")
        opened = body(source, r"void\s+Open\s*\(")
        absent = opened[:opened.index("return;")]
        self.assertIn("if (!g_hub || !g_module)", absent)
        self.assertIn("util::Notify(hublink::kOpensInHub)", absent)
        callers = {p.name for p in PLUGIN.glob("*.cpp") if "hub::Open(" in text(p)}
        self.assertEqual(callers, {"LettersReading.cpp", "PosterWalls.cpp", "Trophies.cpp", "Frames.cpp"})

    def test_every_call_into_dovahhub_in_hub_cpp_is_guarded(self):
        """each function of Hub.cpp that calls through g_hub checks it first"""
        source = text(PLUGIN / "Hub.cpp")
        for match in re.finditer(r"\n\s+(?:[\w:<>*&]+\s+)+(\w+)\s*\([^;{]*\)\s*\{", source):
            name = match.group(1)
            if name in {"if", "for", "while", "switch"}:
                continue
            fn = body(source[match.start():], re.escape(name) + r"\s*\(")
            if "g_hub->" not in fn:
                continue
            first_call = fn.index("g_hub->")
            self.assertRegex(fn[:first_call], r"!g_hub\b|g_hub &&", name)

    def test_the_other_features_check_the_api_before_using_it(self):
        """hub::Api() is nullptr without DovahHub: every use outside Hub.cpp checks it, except the self-test's calls
        that only DovahHub's own runner can reach (g_host is set only when DovahHub took the self-test)"""
        for path in sorted(PLUGIN.glob("*.cpp")):
            if path.name == "Hub.cpp":
                continue
            lines = text(path).splitlines()
            for i, line in enumerate(lines):
                if "hub::Api()" not in line:
                    continue
                context = "\n".join(lines[max(0, i - 4):i + 3])
                where = f"{path.name}:{i + 1}"
                if path.name == "SelfTest.cpp":
                    self.assertRegex(context, r"g_host|DOVAHHUB_API::HasSelfTest|void OnHostStart|auto\* hub = hub::Api\(\);\s*\n\s*if \(\(info", where)
                    continue
                self.assertNotIn("hub::Api()->", line, where)
                self.assertRegex(context, r"\bhub &&|!hub\b|hub::Api\(\) &&", where)

    def test_the_self_test_says_when_it_runs_without_dovahhub(self):
        start = body(text(PLUGIN / "SelfTest.cpp"), r"bool\s+Start\s*\(\s*std::string_view")
        self.assertIn("if (!hub::Available()) logger::info(\"Self-test: DovahHub isn't running for Keepsakes", start)

    def test_the_playthrough_has_the_no_hub_stage(self):
        playthrough = (ROOT / "src" / "features" / "keepsakes" / "PLAYTHROUGH.md").read_text(encoding="utf-8")
        self.assertIn("## Stage 13: without DovahHub (DKS-30)", playthrough)
        for words in ("Keepsakes can't reach DovahHub, so its tab", "This keepsake opens in DovahHub, and DovahHub isn't running",
                      "Self-test: DovahHub isn't running for Keepsakes"):
            self.assertIn(words, playthrough)


if __name__ == "__main__":
    unittest.main()
