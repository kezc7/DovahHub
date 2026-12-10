// DMN-59, DMN-60, DMN-61: the player's own list in DovahMenu.ini. [Pinned] keeps pin order and a cap; [HiddenMods]
// reads like [HiddenHotkeys]; [CustomHotkeys] lines become hotkeys, with chords kept apart from plain keys.
#include "features/menu/core/Hotkeys.h"
#include "features/menu/core/Ini.h"
#include "features/menu/core/Lists.h"

#include <cstdio>

int RunListTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL lists: %s\n", label);
        }
    };

    // [Pinned]: by number, then file order; bad lines skipped; a key twice keeps its first line.
    const auto pins = Lists::ReadPins(Ini::Parse(
        "[Pinned]\nhotkey:OGaze:iHeadKey:General=3\nmod:DovahStable=1\nmod:Chronicle=3\nsomething=2\nmod:Bad=zero\nmod:Neg=-1\nmod:dovahstable=9\n"));
    check(pins.keys == std::vector<std::string>{ "mod:dovahstable", "hotkey:ogaze:iheadkey:general", "mod:chronicle" },
          "pins in order: by number, ties by file order, lower-case, bad lines and repeats skipped");
    check(pins.highest == 3, "the highest number is remembered, so a new pin goes after the others");
    check(Lists::ReadPins(Ini::Parse("[General]\nHotkey=Home\n")).keys.empty(), "no [Pinned]: no pins");
    check(Lists::PinKey("mod", "DovahStable") == "mod:dovahstable" && Lists::PinKey("hotkey", "OGaze:iHeadKey:General") == "hotkey:ogaze:iheadkey:general",
          "a pin key names the kind of row and its id");
    check(Lists::ValidPinKey("hotkey:custom:photo mode:toggle") && !Lists::ValidPinKey("mods:x") && !Lists::ValidPinKey("mod:") &&
              !Lists::ValidPinKey("mod:a=b") && !Lists::ValidPinKey("mod:a;b") && !Lists::ValidPinKey("mod:[x]"),
          "a pin key the INI can hold");
    check(Lists::kMaxPins == 6, "six pins at most");
    // A pin written as SetPinned writes it (one line, the next number) is read back after the others.
    std::string ini = "[Pinned]\nmod:DovahStable=1\n";
    ini = Ini::SetValue(ini, "Pinned", "mod:dovahworks", std::to_string(Lists::ReadPins(Ini::Parse(ini)).highest + 1));
    ini = Ini::SetValue(ini, "Pinned", "mod:DovahStable", "");
    ini = Ini::SetValue(ini, "Pinned", "mod:chronicle", std::to_string(Lists::ReadPins(Ini::Parse(ini)).highest + 1));
    check(Lists::ReadPins(Ini::Parse(ini)).keys == std::vector<std::string>{ "mod:dovahworks", "mod:chronicle" }, "pin, unpin, pin: the order holds");

    // [HiddenMods]: true values only, lower-case.
    const auto hidden = Lists::ReadHiddenMods(Ini::Parse("[HiddenMods]\nDovahDamage=true\nMiniPets=false\nChronicle=1\n"));
    check(hidden == std::set<std::string>{ "dovahdamage", "chronicle" }, "hidden mods: the true lines, lower-case");

    // [CustomHotkeys]: <Group>:<Label>=<Key>.
    std::vector<std::string> skipped;
    const auto custom = Hotkeys::ParseCustom({ { "Photo Mode:Toggle photo mode", "F12" },
                                               { "Compass:Toggle the compass", "Shift+X" },
                                               { "NoLabel", "F5" },
                                               { "Bad:Key", "NotAKey" },
                                               { "Esc:Closes", "Escape" },
                                               { "Pad:Button", "282" },
                                               { "Photo Mode:Toggle photo mode", "F11" },
                                               { "Mouse:Side", "Mouse 4" } },
                                             &skipped);
    check(custom.size() == 2, "two good lines");
    check(skipped.size() == 6, "no label, not a key, Esc, a number past the keyboard, a repeat and a mouse button are each left out with a line");
    if (custom.size() == 2) {
        check(custom[0].id == "custom:Photo Mode:Toggle photo mode" && custom[0].mod == "Photo Mode" && custom[0].label == "Toggle photo mode" &&
                  custom[0].folder == "custom:Photo Mode" && custom[0].custom && custom[0].modifiers.empty() && Hotkeys::KeyText(custom[0]) == "F12",
              "a plain key: id, group, label, F12");
        check(!custom[1].modifiers.empty() && Hotkeys::KeyText(custom[1]) == "Shift+X", "a chord keeps its modifiers: Shift+X");

        // Shared keys: a chord never shares with a plain key; the same chord does.
        std::vector<Hotkeys::Hotkey> keys = custom;
        Hotkeys::Hotkey x;
        x.id = "Mod:x:General";
        x.mod = "Mod";
        x.label = "Plain X";
        x.code = custom[1].code;
        keys.push_back(x);
        auto again = custom[1];
        again.id = "custom:Other:Also Shift X";
        again.mod = "Other";
        keys.push_back(again);
        Hotkeys::MarkShared(keys, { { custom[1].code, "DovahHub" } });
        check(keys[1].shared.size() == 1 && keys[1].shared[0] == "Other: Toggle the compass", "Shift+X shares only with Shift+X, not with X or a single-key mod");
        check(keys[2].shared.size() == 1 && keys[2].shared[0] == "DovahHub", "plain X shares with the single key X only");

        Hotkeys::SortByMod(keys);
        check(keys[0].mod == "Compass" && keys[1].mod == "Mod" && keys[2].mod == "Other" && keys[3].mod == "Photo Mode",
              "custom groups sit among the others in name order");
        const auto json = Hotkeys::ToJson(custom, { "custom:photo mode:toggle photo mode" });
        check(json.asArray()[0]["custom"].asBool(false) && json.asArray()[0]["hidden"].asBool(false) && json.asArray()[1]["key"].asString() == "Shift+X",
              "the page gets custom: true, the hidden flag and the chord's name");
    }
    return failures;
}
