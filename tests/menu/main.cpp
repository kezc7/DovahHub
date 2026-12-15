// Game-independent tests for the core library. Run from the project root: xmake run dovahmenu-tests

#include "features/menu/core/Catalog.h"
#include "features/menu/core/Ini.h"
#include "features/menu/core/Json.h"
#include "features/menu/core/Keys.h"

#include <cstdio>
#include <filesystem>
#include <string>

namespace
{
    int g_failures = 0;

#define CHECK(expr)                                                                   \
    do {                                                                              \
        if (!(expr)) {                                                                \
            ++g_failures;                                                             \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);               \
        }                                                                             \
    } while (false)

    void Fail(const char* a_what)
    {
        ++g_failures;
        std::printf("FAIL: %s\n", a_what);
    }

    using namespace DovahMenu::Core;

    const Entry* FindId(const std::vector<Entry>& a_entries, std::string_view a_id)
    {
        for (const auto& e : a_entries) {
            if (ToLower(e.id) == ToLower(a_id)) {
                return &e;
            }
        }
        return nullptr;
    }

    void TestJson()
    {
        // DHUB-214 (DovahHub's DHUB-140): a byte that isn't UTF-8 (a cp1252 plugin name) is written as U+FFFD; UTF-8 is kept
        CHECK(Json(std::string("Caf\xE9 \x92s")).dump() == "\"Caf\\ufffd \\ufffds\"");
        CHECK(Json(std::string("Caf\xC3\xA9 \xE6\xA8\xA1 \xF0\x9F\x90\x89")).dump() == "\"Caf\xC3\xA9 \xE6\xA8\xA1 \xF0\x9F\x90\x89\"");
        CHECK(Json(std::string("\xC0\xAF \xED\xA0\x80 \xE6\xA8")).dump() == "\"\\ufffd\\ufffd \\ufffd\\ufffd\\ufffd \\ufffd\\ufffd\"");
        std::string error;
        const auto parsed = Json::Parse(R"({"a": 1, "b": [true, null, "xé\n"], "c": {"d": -2.5}, // comment
            "e": "tail", })", &error);
        CHECK(parsed.has_value());
        if (!parsed) {
            std::printf("  %s\n", error.c_str());
            return;
        }
        CHECK((*parsed)["a"].asNumber() == 1);
        CHECK((*parsed)["b"].isArray() && (*parsed)["b"].asArray().size() == 3);
        CHECK((*parsed)["b"].asArray()[2].asString() == "x\xC3\xA9\n");
        CHECK((*parsed)["c"]["d"].asNumber() == -2.5);
        CHECK(parsed->text("a") == "1");
        CHECK(parsed->text("missing", "dflt") == "dflt");
        CHECK(!Json::Parse("{\"a\":", &error).has_value());

        Json::Object o;
        o["s"] = "<script>\xE2\x80\xA8\"q\"";  // '<' and U+2028 must come out escaped
        o["n"] = 3;
        o["t"] = true;
        const std::string dumped = Json(o).dump();
        const std::string expected = std::string("{\"n\":3,\"s\":\"") + "\\" + "u003cscript>" + "\\" + "u2028" + "\\\"q\\\"\",\"t\":true}";
        CHECK(dumped == expected);
        if (dumped != expected) {
            std::printf("  got      %s\n  expected %s\n", dumped.c_str(), expected.c_str());
        }
        const auto back = Json::Parse(dumped);
        CHECK(back && (*back)["s"].asString() == o["s"].asString());
    }

    void TestKeys()
    {
        CHECK(Keys::FromName("Home") == 0xC7u);
        CHECK(Keys::FromName("home") == 0xC7u);
        CHECK(Keys::FromName("F11") == 0x57u);
        CHECK(Keys::FromName("n") == 0x31u);
        CHECK(Keys::FromName("199") == 0xC7u);
        CHECK(Keys::FromName("0xC7") == 0xC7u);
        CHECK(!Keys::FromName("none"));
        CHECK(!Keys::FromName(""));
        CHECK(!Keys::FromName("Banana"));
        CHECK(Keys::ToName(0xC7) == "Home");
        CHECK(Keys::ToName(0x31) == "N");
        CHECK(Keys::ToName(0xEE) == "Key 0xEE");

        const auto plain = Keys::ParseChord("F3");
        CHECK(plain && plain->key == 0x3Du && plain->modifiers.empty());
        CHECK(plain && Keys::ChordName(*plain) == "F3");
        const auto shiftB = Keys::ParseChord(" shift + b ");
        CHECK(shiftB && shiftB->key == 0x30u && shiftB->modifiers.size() == 1 && shiftB->modifiers[0] == 0x2Au);
        CHECK(shiftB && Keys::ChordName(*shiftB) == "Shift+B");
        const auto three = Keys::ParseChord("Ctrl+Alt+M");
        CHECK(three && three->key == 0x32u && three->modifiers.size() == 2 && three->modifiers[0] == 0x1Du && three->modifiers[1] == 0x38u);
        CHECK(three && Keys::ChordName(*three) == "Ctrl+Alt+M");
        const auto explicitSide = Keys::ParseChord("RightShift+F3");
        CHECK(explicitSide && explicitSide->modifiers.size() == 1 && explicitSide->modifiers[0] == 0x36u);
        CHECK(explicitSide && Keys::ChordName(*explicitSide) == "RightShift+F3");
        const auto numpadPlus = Keys::ParseChord("Shift+NumpadPlus");
        CHECK(numpadPlus && numpadPlus->key == 0x4Eu);
        CHECK(!Keys::ParseChord("Shift+Banana"));
        CHECK(!Keys::ParseChord("Banana+B"));
        CHECK(!Keys::ParseChord(""));
    }

    void TestIni()
    {
        const auto ini = Ini::Parse("; comment\n[General]\nHotkey = Insert\nPauseGame=yes\n\n[RelayKeys]\nDovahHub=N\n[Hidden]\nFoo=true\nBar=0\n");
        CHECK(ini.getString("general", "hotkey", "") == "Insert");
        CHECK(ini.getBool("General", "PauseGame", false));
        CHECK(ini.getBool("General", "Missing", true));
        CHECK(ini.get("RelayKeys", "dovahhub").value_or("") == "N");
        const auto* hidden = ini.section("Hidden");
        CHECK(hidden && hidden->entries.size() == 2);

        // SetValue keeps comments, order and line endings, and edits only the one line.
        const std::string file = "; top\r\n[General]\r\n; the key\r\nHotkey=Home\r\nPauseGame=false\r\n\r\n[RelayKeys]\r\n;DovahHub=N\r\n";
        const std::string swapped = Ini::SetValue(file, "general", "hotkey", "F11");
        CHECK(swapped == "; top\r\n[General]\r\n; the key\r\nHotkey=F11\r\nPauseGame=false\r\n\r\n[RelayKeys]\r\n;DovahHub=N\r\n");
        CHECK(Ini::Parse(swapped).getString("General", "Hotkey", "") == "F11");
        const std::string added = Ini::SetValue(file, "General", "ShowUnopenable", "false");
        CHECK(added == "; top\r\n[General]\r\n; the key\r\nHotkey=Home\r\nPauseGame=false\r\nShowUnopenable=false\r\n\r\n[RelayKeys]\r\n;DovahHub=N\r\n");
        const std::string relay = Ini::SetValue(file, "RelayKeys", "DovahHub", "Shift+N");
        CHECK(Ini::Parse(relay).getString("RelayKeys", "dovahhub", "") == "Shift+N");
        CHECK(relay.find(";DovahHub=N") != std::string::npos);  // the comment stays
        CHECK(Ini::SetValue(relay, "RelayKeys", "dovahhub", "") == file);
        const std::string fresh = Ini::SetValue("[General]\nHotkey=Home\n", "Hidden", "Foo", "true");
        CHECK(fresh == "[General]\nHotkey=Home\n\n[Hidden]\nFoo=true\n");
        CHECK(Ini::SetValue("[General]\nHotkey=Home\n", "Hidden", "Foo", "") == "[General]\nHotkey=Home\n");

        // DMN-41: a hidden Hotkeys row survives a reload. Hiding writes one [HiddenHotkeys] line; the next load reads
        // it back as Settings::Load does (a true value hides; the id keeps its colons; case is ignored); showing the
        // row again removes the line and leaves the file as it was.
        const std::string defaults = "[General]\r\nHotkey=Home\r\n\r\n[HiddenHotkeys]\r\n; Entries you hid\r\n\r\n[Debug]\r\nSelfTest=false\r\n";
        const std::string hid = Ini::SetValue(defaults, "HiddenHotkeys", "OGaze:iHeadKey:General", "true");
        const auto reloaded = Ini::Parse(hid);
        CHECK(reloaded.getBool("HiddenHotkeys", "ogaze:iheadkey:general", false));
        CHECK(reloaded.section("HiddenHotkeys") && reloaded.section("HiddenHotkeys")->entries.size() == 1);
        CHECK(reloaded.getString("General", "Hotkey", "") == "Home" && !reloaded.getBool("Debug", "SelfTest", true));
        const std::string shownAgain = Ini::SetValue(hid, "HiddenHotkeys", "OGaze:iHeadKey:General", "");
        CHECK(shownAgain == defaults);
        CHECK(!Ini::Parse(shownAgain).getBool("HiddenHotkeys", "OGaze:iHeadKey:General", false));
    }

    void TestCatalog()
    {
        const auto chord = [](const char* a_text) { return Keys::ParseChord(a_text).value_or(Keys::Chord{}); };
        CHECK(Keys::SameKey(chord("Shift+N"), chord("RightShift+N")));
        CHECK(Keys::SameKey(chord("Ctrl+Alt+M"), chord("Alt+Ctrl+M")));
        CHECK(!Keys::SameKey(chord("N"), chord("Shift+N")));
        CHECK(!Keys::SameKey(Keys::Chord{}, Keys::Chord{}));

        const std::filesystem::path data = std::filesystem::path("tests") / "menu" / "fixtures" / "Data";
        CHECK(std::filesystem::is_directory(data));
        std::vector<std::string> log;
        // Every folder is looked at; Merge keeps the ones DovahMenu can open. Broken's manifest is logged and skipped.
        const auto magelight = ScanMagelight(data / "Magelight", &log);
        CHECK(magelight.size() == 6);
        CHECK(log.size() == 1);
        const auto* compass = FindId(magelight, "CompassPlus");
        CHECK(compass && compass->method == OpenMethod::MagelightUIMode && compass->viewName == "settings" && compass->hotkey == "F11" && compass->viewPauses);
        const auto* hud = FindId(magelight, "HudOnly");
        CHECK(hud && hud->method == OpenMethod::MagelightToggleVisible && hud->name == "Hud Only");
        const auto* gaze = FindId(magelight, "Gaze");
        CHECK(gaze && gaze->method == OpenMethod::None);  // a page and its own INI: no key guessing any more

        const auto prisma = ScanPrisma(data / "PrismaUI" / "views", &log);
        CHECK(prisma.size() == 4);          // Secret's dovahmenu.json hides it
        CHECK(!FindId(prisma, "Secret"));
        const auto* hub = FindId(prisma, "DovahHub");
        CHECK(hub && hub->method == OpenMethod::RelayKey && Keys::ChordName(hub->relay) == "N");
        const auto* tailor = FindId(prisma, "Tailor");
        CHECK(tailor && tailor->method == OpenMethod::None && tailor->name == "Tailor");
        CHECK(tailor && tailor->names.size() == 4 && tailor->names.at("fr") == "Tailleur" && !tailor->names.count("ja"));
        const auto* bare = FindId(prisma, "Bare");
        CHECK(bare && bare->method == OpenMethod::None);

        const auto registered = [](const char* a_id, const char* a_name, const char* a_hotkey, std::uint32_t a_entry, bool a_enabled = true) {
            Entry e;
            e.id = a_id;
            e.name = a_name;
            e.hotkey = a_hotkey;
            e.callbackEntry = a_entry;
            e.enabled = a_enabled;
            return e;
        };
        std::vector<Entry> mods{
            registered("Chronicle", "Chronicle", "Shift+N", 1),
            registered("DovahHub", "", "", 2),                     // borrows the scan's name and key
            registered("DovahHub.stables", "Stables", "", 3),      // a sub-entry: not listed
            registered("Sleeping", "Sleeping", "F7", 4, false),    // disabled: not listed
            registered("DovahMenu", "DovahMenu", "", 5),           // itself: never listed
        };
        MergeOptions options;
        options.hubKey = Keys::kHome;
        options.relayKeys["tailor"] = chord("F9");
        options.relayKeys["gaze"] = chord("Home");                 // the hub's own key: refused
        const auto merged = Merge(mods, magelight, prisma, options);
        std::string order;
        for (const auto& e : merged) {
            order += e.id + ",";
        }
        // Only what DovahMenu can open, by name: no folders without a key, no sub-entries, no disabled mods.
        CHECK(order == "Chronicle,CompassPlus,DovahHub,HudOnly,Tailor,");
        const auto* listedHub = FindId(merged, "DovahHub");
        CHECK(listedHub && listedHub->method == OpenMethod::Callback && listedHub->name == "DovahHub" && listedHub->hotkey == "N");
        const auto* listedTailor = FindId(merged, "Tailor");
        CHECK(listedTailor && listedTailor->method == OpenMethod::RelayKey && Keys::ChordName(listedTailor->relay) == "F9");
        const auto* listedHud = FindId(merged, "HudOnly");
        CHECK(listedHud && listedHud->relay.empty());               // its Home key is DovahMenu's: no relay fallback

        const auto json = ToJson(merged).dump();
        CHECK(json.find("\"Tailleur\"") != std::string::npos);
        CHECK(json.find("description") == std::string::npos && json.find("framework") == std::string::npos);
        const auto parsed = Json::Parse(json);
        CHECK(parsed && parsed->isArray() && parsed->asArray().size() == 5);

        CHECK(FindKeyOwner(merged, chord("Home"), options) == "DovahMenu");
        CHECK(FindKeyOwner(merged, chord("RightShift+N"), options) == "Chronicle");
        CHECK(FindKeyOwner(merged, chord("N"), options) == "DovahHub");
        CHECK(FindKeyOwner(merged, chord("F9"), options) == "Tailor");
        CHECK(FindKeyOwner(merged, chord("F11"), options) == "CompassPlus");
        CHECK(FindKeyOwner(merged, chord("F2"), options).empty());
        CHECK(FindKeyOwner(merged, Keys::Chord{}, options).empty());
    }
}

int RunRegressionTests();
int RunLauncherTests();
int RunPadTests();
int RunHookSiteTests();
int RunPacerTests();
int RunSelfTestTests();
int RunOpenCheckTests();
int RunHotkeyTests();
int RunPageReloadTests();
int RunRouteTests();
int RunListTests();
int RunModSettingsTests();  // DHUB-214
int RunComboSettingTests();  // DHUB-253
int RunPadPressTests();  // DHUB-254
int RunPageUpTests();  // DHUB-214

int main()
{
    TestJson();
    TestKeys();
    TestIni();
    TestCatalog();
    g_failures += RunRegressionTests();
    g_failures += RunLauncherTests();
    g_failures += RunPadTests();
    g_failures += RunHookSiteTests();
    g_failures += RunPacerTests();
    g_failures += RunSelfTestTests();
    g_failures += RunOpenCheckTests();
    g_failures += RunHotkeyTests();
    g_failures += RunPageReloadTests();
    g_failures += RunRouteTests();
    g_failures += RunListTests();
    g_failures += RunModSettingsTests();
    g_failures += RunComboSettingTests();
    g_failures += RunPadPressTests();
    g_failures += RunPageUpTests();
    if (g_failures) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
