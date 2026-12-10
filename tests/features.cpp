// DHUB-213 (merge cut 1): Settings > Features and DovahHub.ini [Features] (src/Features.h): the switches read and
// written, what runs at the start, the restart note, and the Damage settings file copied from DovahDamage's.
#include "Features.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

static int g_failed = 0;
static void Check(bool a_ok, const char* a_what)
{
    if (!a_ok) {
        std::printf("FAIL %s\n", a_what);
        ++g_failed;
    }
}

static std::string Slurp(const std::filesystem::path& a_path)
{
    std::ifstream in(a_path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

static void Spit(const std::filesystem::path& a_path, const std::string& a_text)
{
    std::filesystem::create_directories(a_path.parent_path());
    std::ofstream(a_path, std::ios::binary | std::ios::trunc) << a_text;
}

int main(int argc, char** argv)
{
    using namespace DovahHub::Features;

    // reading
    Check(Read("") == Switches{}, "a new install has Damage and its numbers on");
    Check(Read("[General]\nTheme=skyrim\n") == Switches{}, "a DovahHub.ini from before the merge has both on");
    Check(Read("[Features]\nDamage=false\nDamageNumbers=true\n") == Switches{ false, true }, "Damage=false is read");
    Check(Read("[Features]\r\nDamage = true\r\nDamageNumbers = 0\r\n") == Switches{ true, false }, "CRLF, spaces and 0 are read");
    Check(Read("; Damage=false\n#DamageNumbers=false\n") == Switches{}, "comments are skipped");
    Check(Read("DamageLog=false\nNoDamage=false\n") == Switches{}, "only the exact key names count");
    {
        std::vector<std::string> bad;
        const auto read = Read("Damage=maybe\nDamageNumbers=false\n", &bad);
        Check(read.damage && !read.damageNumbers, "a value that isn't a switch keeps the default");
        Check(bad.size() == 1 && bad[0] == "Damage", "and is named for the log");
    }
    {
        Switches s;
        Check(!ReadKey("Theme", "false", s) && s == Switches{}, "a key that isn't a switch is left to the rest of the parser");
        Check(ReadKey("DamageNumbers", "false", s) && !s.damageNumbers, "ReadKey sets the switch");
    }

    // writing: what Section writes, Read reads back
    for (const Switches s : { Switches{ true, true }, Switches{ true, false }, Switches{ false, true }, Switches{ false, false } }) {
        Check(Read(Section(s)) == s, "Section and Read agree");
    }
    Check(Section({}).rfind("[Features]\n", 0) == 0, "the section starts with its header");

    // DHUB-217: Keepsakes is off by default and has no row, so its key is in DovahHub.ini only once set by hand
    {
        Check(!Switches{}.keepsakes && !Read("").keepsakes, "Keepsakes is off on a new install");
        Check(Section({}).find("Keepsakes") == std::string::npos, "nor is its key written while it's off");
        Switches on;
        on.keepsakes = true;
        Check(Read("[Features]\nKeepsakes=true\n") == on, "Keepsakes=true is read");
        Check(Section(on).find("\nKeepsakes=true\n") != std::string::npos && Read(Section(on)) == on, "and written back, so a re-save keeps it");
        std::vector<std::string> bad;
        Check(!Read("Keepsakes=maybe\n", &bad).keepsakes && bad.size() == 1 && bad[0] == "Keepsakes", "a bad value keeps it off, and is named");
        Check(Decide(on, false).keepsakes && !Decide({}, false).keepsakes, "it runs only when turned on");
        const auto old = Decide(on, false, false, false, true);
        Check(!old.keepsakes && old.oldKeepsakesDll, "the old DovahHubKeepsakes.dll keeps it off, and is remembered");
        const auto oldOff = Decide({}, false, false, false, true);
        Check(!oldOff.keepsakes && oldOff.oldKeepsakesDll, "while it's off, the old DLL is only noted");
    }

    // the start
    {
        const auto r = Decide({ true, true }, false);
        Check(r.damage && r.damageNumbers && !r.oldDamageDll, "both on run both");
        const auto off = Decide({ false, true }, false);
        Check(!off.damage && !off.damageNumbers, "Damage off runs no numbers either");
        const auto quiet = Decide({ true, false }, false);
        Check(quiet.damage && !quiet.damageNumbers, "numbers off keeps the record");
        const auto old = Decide({ true, true }, true);
        Check(!old.damage && !old.damageNumbers && old.oldDamageDll, "the old DovahDamage.dll keeps Damage off");
    }

    // the restart note
    {
        const auto running = Decide({ true, true }, false);
        Check(RestartNote({ true, true }, running) == Note::None, "no change, no note");
        Check(RestartNote({ false, true }, running) == Note::DamageOff, "Damage turned off");
        Check(RestartNote({ true, false }, running) == Note::DamageNumbersOff, "numbers turned off");
        Check(RestartNote({ false, false }, running) == Note::DamageOff, "both off says Damage");
        const auto stopped = Decide({ false, true }, false);
        Check(RestartNote({ true, true }, stopped) == Note::DamageOn, "Damage turned on");
        Check(RestartNote({ false, false }, stopped) == Note::None, "numbers changed while Damage is off is no change");
        const auto quiet = Decide({ true, false }, false);
        Check(RestartNote({ true, true }, quiet) == Note::DamageNumbersOn, "numbers turned on");
        Check(RestartNote({ true, true }, Decide({ true, true }, true)) == Note::OldDamageDll, "the old DLL's note comes first");
        Check(NoteKey(Note::None).empty() && NoteKey(Note::DamageOff) == "damageOff" && NoteKey(Note::OldDamageDll) == "oldDamageDll",
              "the keys the page reads");
    }

    // DHUB-214: the list of mod menus (ModMenus), on by default (Q14), off with DovahMenu.dll loaded or without Magelight
    {
        Check(Read("").menu, "a new install has the list on");
        Check(!Read("[Features]\nModMenus=false\n").menu && Read("[Features]\nModMenus=false\n").damage, "ModMenus=false is read on its own");
        for (const bool on : { true, false }) {
            Switches s;
            s.menu = on;
            Check(Read(Section(s)) == s, "Section and Read agree on ModMenus");
        }
        const auto running = Decide({}, false, false);
        Check(running.menu && !running.oldMenuDll && MenuNote({}, running) == Note::None, "on, no note");
        const auto old = Decide({}, false, true);
        Check(!old.menu && old.oldMenuDll && MenuNote({}, old) == Note::OldMenuDll, "DovahMenu.dll keeps it off and says why");
        Check(old.damage, "and Damage is not affected");
        auto bare = Decide({}, false, false);
        NoMagelight(bare);
        Check(!bare.menu && MenuNote({}, bare) == Note::MenuNoMagelight, "without Magelight it is off: Needs Magelight");
        Switches off;
        off.menu = false;
        Check(MenuNote(off, bare) == Note::None, "turned off without Magelight: nothing to say");
        Check(MenuNote(off, running) == Note::MenuOff && MenuNote({}, Decide(off, false, false)) == Note::MenuOn, "restart notes");
        Check(RestartNote({}, old) == Note::None, "the list's notes stay off Damage's row");
        Check(NoteKey(Note::OldMenuDll) == "oldMenuDll" && NoteKey(Note::MenuNoMagelight) == "menuNoMagelight" &&
                  NoteKey(Note::MenuOn) == "menuOn" && NoteKey(Note::MenuOff) == "menuOff",
              "the list's keys the page reads");
    }

    // DHUB-215: Heraldry, on by default (Q3), off with DovahHeraldry.dll loaded
    {
        Check(Read("").heraldry, "a new install has Heraldry on");
        Check(!Read("[Features]\nHeraldry=false\n").heraldry && Read("[Features]\nHeraldry=false\n").menu, "Heraldry=false is read on its own");
        Check(Read("[General]\nbHeraldry=false\n").heraldry, "another key that only contains the name is not the switch");
        for (const bool on : { true, false }) {
            Switches s;
            s.heraldry = on;
            Check(Read(Section(s)) == s, "Section and Read agree on Heraldry");
        }
        Check(Section({}).find("\nHeraldry=true\n") != std::string::npos, "the section writes Heraldry");
        const auto running = Decide({}, false, false, false);
        Check(running.heraldry && !running.oldHeraldryDll && HeraldryNote({}, running) == Note::None, "on, no note");
        const auto old = Decide({}, false, false, true);
        Check(!old.heraldry && old.oldHeraldryDll && HeraldryNote({}, old) == Note::OldHeraldryDll, "DovahHeraldry.dll keeps it off and says why");
        Check(old.damage && old.menu, "and leaves the other features on");
        Switches off;
        off.heraldry = false;
        Check(HeraldryNote(off, running) == Note::HeraldryOff && HeraldryNote({}, Decide(off, false, false, false)) == Note::HeraldryOn, "restart notes");
        Check(RestartNote({}, old) == Note::None && MenuNote({}, old) == Note::None, "Heraldry's notes stay off the other rows");
        Check(NoteKey(Note::OldHeraldryDll) == "oldHeraldryDll" && NoteKey(Note::HeraldryOn) == "heraldryOn" && NoteKey(Note::HeraldryOff) == "heraldryOff",
              "Heraldry's keys the page reads");
    }

    // the Damage settings file
    {
        const std::filesystem::path root = argc > 1 ? argv[1] : "build/features-test";
        std::error_code error;
        std::filesystem::remove_all(root, error);
        const auto target = root / "SKSE" / "Plugins" / "DovahHub-Damage.ini";
        const auto old = root / "Data" / "SKSE" / "Plugins" / "DovahDamage.ini";
        std::string detail;

        Check(PrepareIni(target, old, "default\r\n", detail) == IniStep::Default && Slurp(target) == "default\r\n",
              "no old file writes the default");
        Check(PrepareIni(target, old, "other\r\n", detail) == IniStep::Kept && Slurp(target) == "default\r\n", "a file already there is kept");

        std::filesystem::remove(target, error);
        const std::string mine = "[Numbers]\r\nScale=1.25\r\n; mine\r\n\xEF\xBB\xBF";
        Spit(old, mine);
        Check(PrepareIni(target, old, "default\r\n", detail) == IniStep::Copied && Slurp(target) == mine, "the old file is copied byte for byte");
        Check(Slurp(old) == mine, "and left where it was");
        Check(!std::filesystem::exists(std::filesystem::path(target) += L".tmp"), "no temporary file is left");
        Spit(old, "changed\r\n");
        Check(PrepareIni(target, old, "default\r\n", detail) == IniStep::Kept && Slurp(target) == mine, "it is copied once only");
        std::filesystem::remove_all(root, error);
    }

    if (g_failed) {
        return EXIT_FAILURE;
    }
    std::printf("PASS features: [Features] read and written, the old DLLs keep Damage and the list off, restart notes, the settings file copied once\n");
    return EXIT_SUCCESS;
}
