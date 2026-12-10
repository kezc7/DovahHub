// DMN-35: reading other mods' MCM Helper hotkeys (tests/menu/fixtures/Data/MCM).
#include "features/menu/core/Hotkeys.h"

#include <cstdio>
#include <string>

int RunHotkeyTests()
{
    using namespace DovahMenu::Core;
    namespace HK = DovahMenu::Core::Hotkeys;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL hotkeys: %s\n", label);
        }
    };
    const auto has = [](const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; };
    const auto find = [](const std::vector<HK::Hotkey>& keys, std::string_view id) -> const HK::Hotkey* {
        for (const auto& key : keys) {
            if (key.id == id) {
                return &key;
            }
        }
        return nullptr;
    };

    // ---- translations ----
    const std::string utf16 = std::string("\xFF\xFE", 2) + std::string("$\0K\0\t\0\xE9\0t\0\xE9\0\r\0\n\0", 18);
    auto dictionary = HK::ParseTranslations(utf16);
    check(dictionary.size() == 1 && dictionary["$K"] == "\xC3\xA9t\xC3\xA9", "a UTF-16 translation file (the game's own format) reads as UTF-8");
    dictionary = HK::ParseTranslations("\xEF\xBB\xBF$A\tOne\n$B\t  Two  \nno tab here\nplain\tnot a key\n");
    check(dictionary.size() == 2 && dictionary["$A"] == "One" && dictionary["$B"] == "Two", "a UTF-8 file works too; only $keys with a tab count");

    const HK::Dictionary french{ { "$Open", "Ouvrir" }, { "$Yes", "Oui" } };
    const HK::Dictionary english{ { "$Open", "Open" }, { "$Yes", "Yes" }, { "$No", "No" }, { "$Group {}", "Group {}" }, { "$CASE", "Case" } };
    check(HK::Translate("$Open", french, english) == "Ouvrir", "a translation key in the game's language");
    check(HK::Translate("$No", french, english) == "No", "falls back to English");
    check(HK::Translate("$Unknown_Key", french, english) == "Unknown_Key", "then to the raw text, without its '$'");
    check(HK::Translate("Plain text", french, english) == "Plain text", "plain text stays as it is");
    check(HK::Translate("$Group {3}", {}, english) == "Group 3", "\"$Group {3}\" fills \"$Group {}\" (SkyUI's numbered groups)");
    check(HK::Translate("{$Yes}/{$No}", french, english) == "Oui/No", "\"{$Yes}/{$No}\" is translated part by part");
    check(HK::Translate("$case", {}, english) == "Case", "a key in another case still matches");
    check(HK::Translate("   ", {}, english).empty(), "nothing in, nothing out");

    // ---- key names ----
    check(HK::KeyName(0x22) == "G" && HK::KeyName(0x2A) == "Left Shift" && HK::KeyName(0x4C) == "Num 5" && HK::KeyName(0x3B) == "F1",
          "keyboard keys are named as players know them");
    check(HK::KeyName(259) == "Mouse 4" && HK::KeyName(264) == "Mouse Wheel Up" && HK::KeyName(276) == "A", "mouse and controller codes (SKSE's numbering)");
    check(HK::KeyName(0x54) == "Key 84", "an unnamed code still shows");
    check(HK::WhyNotSendable(0x22).empty() && HK::WhyNotSendable(256).empty() && HK::WhyNotSendable(263).empty(),
          "keyboard keys and mouse buttons can be pressed");
    check(has(HK::WhyNotSendable(1), "Esc") && has(HK::WhyNotSendable(264), "Mouse Wheel Up") && has(HK::WhyNotSendable(276), "controller") &&
              has(HK::WhyNotSendable(888), "isn't a key code") && !HK::WhyNotSendable(0).empty(),
          "Esc, the wheel, controller buttons and codes that aren't keys can't, each with its reason");

    // ---- the fixture mods ----
    const auto data = std::filesystem::path("tests") / "menu" / "fixtures" / "Data";
    std::vector<std::string> skipped;
    auto keys = HK::Scan(data, "ENGLISH", &skipped);
    std::string order;
    for (const auto& key : keys) {
        order += key.id + ",";
    }
    check(order == "Alpha:iOpen:General,Alpha:iToggle:General,Alpha:iNested:General,Alpha:iJson:General,Alpha:iGroup:Groups,Alpha:iBoth:Groups,"
                   "Alpha:iMouse:Groups,Beta:iKey:Main,",
          "every bound keymap, nested groups included, by mod name then in the config's order");
    const auto* open = find(keys, "Alpha:iOpen:General");
    check(open && open->mod == "Alpha Mod" && open->label == "Open the Alpha panel" && open->code == 0x31 && open->from == "default",
          "the mod's name and the label come through its translation file; the key from its settings.ini (an inline comment is ignored)");
    const auto* toggle = find(keys, "Alpha:iToggle:General");
    check(toggle && toggle->code == 35 && toggle->from == "player", "the player's MCM\\Settings INI wins over the mod's default");
    const auto* nested = find(keys, "Alpha:iNested:General");
    check(nested && nested->code == 21, "a keymap inside a group's content is found");
    const auto* json = find(keys, "Alpha:iJson:General");
    check(json && json->code == 48 && json->from == "config", "with no INI value, the config's own defaultValue");
    const auto* group = find(keys, "Alpha:iGroup:Groups");
    check(group && group->label == "Group 2" && group->code == 59, "\"$Group {2}\" reads \"Group 2\"");
    const auto* both = find(keys, "Alpha:iBoth:Groups");
    check(both && both->label == "Yes/No", "\"{$Yes}/{$No}\" reads \"Yes/No\"");
    const auto* mouse = find(keys, "Alpha:iMouse:Groups");
    check(mouse && mouse->label == "iMouse:Groups" && mouse->code == 259, "no text: the id stands in; a mouse button is kept");
    const auto* beta = find(keys, "Beta:iKey:Main");
    check(beta && beta->mod == "Beta" && beta->label == "Beta key", "the translation file is named after modName, not the folder (UTF-8 with a BOM)");

    std::string why;
    for (const auto& line : skipped) {
        why += line + "\n";
    }
    check(skipped.size() == 11, "eleven left out: ten keymaps and one broken config");
    check(has(why, "Alpha Mod: \"Unbound\": no key bound"), "an unbound key (-1) is left out");
    check(has(why, "\"Script key\": its key is kept by the mod's own script"), "a keymap with no source is left out, saying so");
    check(has(why, "\"Property key\": its key is kept as PropertyValueInt"), "an unknown source is named");
    check(has(why, "\"Bad id\": its id \"NoColon\" isn't \"<key>:<section>\""), "an id that isn't key:section");
    check(has(why, "\"Missing\": no key in MCM\\Settings\\Alpha.ini or its settings.ini"), "a key with no value anywhere");
    check(has(why, "\"Oversized INI key\": its key (MCM\\Settings\\Alpha.ini value) isn't a whole number in range") &&
              has(why, "\"Oversized JSON key\": its key (its config.json value) isn't a whole number in range"),
          "numbers outside the integer range are rejected in both the INI and the JSON default, saying where");
    check(has(why, "\"Pad\": it's on a controller button (A)") && has(why, "\"Big\": 888 isn't a key code") && has(why, "\"Esc key\": it's Esc"),
          "controller buttons, codes that aren't keys, and Esc are left out with their reasons");
    check(has(why, "Broken: its config.json can't be read"), "a config.json that isn't JSON is named");
    check(!has(why, "Empty") && !has(why, "NoKeys"), "a folder with no config, or no keymaps, isn't worth a line");

    skipped.clear();
    const auto frenchKeys = HK::Scan(data, "FRENCH", &skipped);
    const auto* openFr = find(frenchKeys, "Alpha:iOpen:General");
    const auto* bothFr = find(frenchKeys, "Alpha:iBoth:Groups");
    check(openFr && openFr->label == "Ouvrir le panneau Alpha" && openFr->mod == "Alpha Mod" && bothFr && bothFr->label == "Oui/No",
          "in French: French where the mod has it, English where it doesn't");
    check(HK::Scan(data / "nowhere", "ENGLISH", nullptr).empty(), "no MCM folder, no hotkeys");

    // ---- conflicts and the page's list ----
    HK::MarkShared(keys, { { 0xC7, "DovahMenu" }, { 0x31, "Tailor" } });
    check(toggle && toggle->shared == std::vector<std::string>{ "Beta: Beta key" } && beta && beta->shared == std::vector<std::string>{ "Alpha Mod: Toggle" },
          "two mods on one key each name the other");
    check(open && open->shared == std::vector<std::string>{ "Tailor" }, "a key DovahMenu presses for a listed mod counts too");
    check(nested && nested->shared.empty(), "a key nobody else uses has no note");
    const auto list = HK::ToJson(keys, { "alpha:inested:general" });
    check(list.isArray() && list.asArray().size() == keys.size(), "every hotkey goes to the page, hidden ones too");
    const auto& first = list.asArray()[0];
    check(first.text("id") == "Alpha:iOpen:General" && first.text("mod") == "Alpha Mod" && first.text("label") == "Open the Alpha panel" &&
              first.text("key") == "N" && !first["hidden"].asBool(false) && first["shared"].isArray() && first["shared"].asArray().size() == 1,
          "a row: id, mod, label, the key's name and who shares it");
    check(list.asArray()[2]["hidden"].asBool(false), "a hidden one is marked, matched without case");
    check(HK::Summary(keys, skipped.size()) == "8 hotkeys from 2 mods, 3 of them on a key something else also uses; 11 left out", "the load line");
    return failures;
}
