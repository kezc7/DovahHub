#pragma once
// Data\SKSE\Plugins\DovahHub-Menu.ini: the opening key, the pad combo, [RelayKeys] and [Debug] SelfTest. The
// language follows DovahHub when it is installed, otherwise the game's.

#include "features/menu/core/Catalog.h"
#include "features/menu/core/Hotkeys.h"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

namespace DovahMenu::Settings
{
    struct Values
    {
        std::uint32_t hotkey = 0xC7;  // Home
        // DHUB-253: LB+X (the default), Back+Start, Back+Y or Off (core/ComboSetting.h). Off for the session when the INI says
        // LB+X and DovahHub's own controller open chord is LB + X too.
        std::string controllerCombo = "LB+X";
        bool chronicleLbX = false;  // Chronicle.json's pad opener is LB+X as well (a warning, not a refusal)
        std::string locale = "en";
        bool selfTest = false;  // [Debug] SelfTest: run the self-test once after the next load (DMN-29)
        std::set<std::string> hiddenHotkeys;  // [HiddenHotkeys] (DMN-35): lower-case ids the player hid
        DovahMenu::Core::MergeOptions merge;
        std::vector<std::string> pinned;      // [Pinned] (DMN-59): "mod:<id>" / "hotkey:<id>", lower-case, in pin order
        long pinHighest = 0;                  // the largest order number in [Pinned]
        std::set<std::string> hiddenMods;     // [HiddenMods] (DMN-60): lower-case ids
        std::vector<DovahMenu::Core::Hotkeys::Hotkey> customHotkeys;  // [CustomHotkeys] (DMN-61)
    };

    // The game folder (where SkyrimSE.exe is); MO2's virtual Data is visible under it.
    std::filesystem::path GamePath();
    std::filesystem::path DataPath();
    // DHUB-214: where the settings file is (DovahHub-Menu.ini beside DovahHub.ini), before Load.
    void SetIniPath(std::filesystem::path a_path);

    void Load();
    const Values& Get();

    // DovahHub's language ("de"), or "" for the game's. True when the language changed.
    bool SetLanguage(std::string_view a_code);

    // "hotkey" or "controllerCombo": validated, applied (the hub key is rebound live) and written to the INI.
    DovahMenu::Core::Json Apply(std::string_view a_key, const DovahMenu::Core::Json& a_value);
    DovahMenu::Core::Json Snapshot();  // {"hotkey", "controllerCombo"}
    std::string Text(std::string_view a_key);
    // The same catalogue text in the game's own language, for text the game draws itself (a notification
    // in its font), which may not have the characters of DovahHub's language.
    std::string GameText(std::string_view a_key);

    // The self-test started from the INI: [Debug] SelfTest goes back to false, so it runs once.
    void ClearSelfTest();

    // DMN-35: the game's sLanguage as its translation files spell it ("ENGLISH", "FRENCH"), "ENGLISH" if unset.
    std::string GameLanguageName();
    // DMN-35: hide (or show again) one of the Hotkeys section's entries, remembered in [HiddenHotkeys].
    bool SetHotkeyHidden(std::string_view a_id, bool a_hidden);

    // DMN-59: pin a row to the top (after the others) or unpin it, in [Pinned]. a_key is "mod:<id>" or "hotkey:<id>".
    enum class PinResult { Saved, Full, NotSaved };
    PinResult SetPinned(std::string_view a_key, bool a_pinned);
    // DMN-60: hide a mod from the list (or show it again), in [HiddenMods]. Hiding also unpins it.
    bool SetModHidden(std::string_view a_id, bool a_hidden);
}
