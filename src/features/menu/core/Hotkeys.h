#pragma once
// DMN-35: other mods' hotkeys, as MCM Helper describes them. A mod built on MCM Helper lists its controls in
// Data\MCM\Config\<folder>\config.json; a control with "type": "keymap" is a key the player can bind. Its
// key is kept as a ModSettingInt: the player's MCM\Settings\<folder>.ini, else the mod's own
// MCM\Config\<folder>\settings.ini, under the control id "<key>:<section>". Its text is often a translation
// key ("$Precision_ToggleKey_OptionText"), resolved through Interface\Translations\<mod>_<LANGUAGE>.txt.
// Nothing here touches the game: the plugin scans, sends and remembers what's hidden.

#include "features/menu/core/Json.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DovahMenu::Core::Hotkeys
{
    struct Hotkey
    {
        std::string id;      // "<folder>:<control id>", e.g. "OGaze:iHeadKey:General"; unique case-insensitively
        std::string folder;  // MCM\Config\<folder>
        std::string mod;     // the mod's name as its MCM shows it, translated
        std::string label;   // the control's text, translated
        std::uint32_t code = 0;  // SKSE's key code: 1-255 keyboard (DirectInput), 256-265 mouse, 266-281 controller
        std::string from;    // where the key came from: "player" (MCM\Settings), "default" (its settings.ini), "config"
        std::vector<std::string> shared;  // who else is on this key, "OGaze: Eye tracking", "DovahMenu"
        // DMN-61: a [CustomHotkeys] line of the player's. Its id is "custom:<Group>:<Label>", its mod the group, its
        // folder "custom:<Group>"; modifiers (Shift+X) go through the relay sequence, a plain key as any other.
        bool custom = false;
        std::vector<std::uint32_t> modifiers;
    };

    // DMN-61: [CustomHotkeys] lines, "<Group>:<Label>=<Key>" (Photo Mode:Toggle photo mode=F12, Compass:Toggle the
    // compass=Shift+X), in the file's order. A line DovahMenu can't use is left out with one line in a_skipped.
    std::vector<Hotkey> ParseCustom(const std::vector<std::pair<std::string, std::string>>& a_lines, std::vector<std::string>* a_skipped);
    // The key as the page shows it: "F12", "Shift+X", "Mouse 4".
    std::string KeyText(const Hotkey& a_hotkey);
    // Puts custom hotkeys among the others, the groups in name order, each group's rows in their own order.
    void SortByMod(std::vector<Hotkey>& a_hotkeys);

    // A translation file's text: UTF-16 with a byte-order mark (what the game ships), else UTF-8. Lines
    // "$KEY<tab>text"; keys kept as written.
    using Dictionary = std::map<std::string, std::string>;
    Dictionary ParseTranslations(std::string_view a_bytes);

    // The text as the game would show it: "$KEY" looked up (exactly, then ignoring case), "$Group {1}" as
    // "$Group {}" with "1" put in, and "{$Group}/{$Ungroup}" part by part; a_primary first (the game's
    // language), then a_english. Not found: the text without its leading '$'.
    std::string Translate(std::string_view a_text, const Dictionary& a_primary, const Dictionary& a_english);

    // The key as players know it: "G", "Left Shift", "Num 5", "Mouse 4", "Mouse Wheel Up", "LB". "Key 123"
    // when it has no name.
    std::string KeyName(std::uint32_t a_code);

    // What DovahMenu can press: a keyboard key or a mouse button. Not Esc (it closes menus), the mouse wheel
    // or a controller button. "" when it can, else why not.
    std::string WhyNotSendable(std::uint32_t a_code);

    // Every keymap under a_data\MCM\Config, in the game's language (a_language: the game's sLanguage,
    // "ENGLISH", "FRENCH" ...). Sorted by mod, then in the config's order. a_skipped gets one line per keymap
    // or config left out, with why.
    std::vector<Hotkey> Scan(const std::filesystem::path& a_data, std::string_view a_language, std::vector<std::string>* a_skipped);

    // Fills each hotkey's shared: the other hotkeys on its key, then a_others (code, who): DovahMenu's own key
    // and the keys DovahMenu presses for listed mods.
    void MarkShared(std::vector<Hotkey>& a_hotkeys, const std::vector<std::pair<std::uint32_t, std::string>>& a_others);

    // [{"id", "mod", "label", "key", "hidden"?, "shared"?}] in a_hotkeys' order. a_hidden: lower-case ids.
    Json ToJson(const std::vector<Hotkey>& a_hotkeys, const std::set<std::string>& a_hidden);

    // A line for the log: "41 hotkeys from 11 mods, 30 of them on a key something else also uses; 50 left out".
    std::string Summary(const std::vector<Hotkey>& a_hotkeys, std::size_t a_skipped);
}
