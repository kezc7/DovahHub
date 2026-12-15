#pragma once
// DHUB-253: DovahHub-Menu.ini [General] ControllerCombo, the controller combo that opens the list. LB+X is the default
// since 0.99.52: Back+Start, the old default, is also DovahPad's safety switch (Start + Back held for 3 s), so holding
// the pair did both. An INI that still has Back+Start is moved to LB+X once, and ControllerComboMoved=true records it,
// so a player who chooses Back+Start again afterwards keeps it. No game types here: tests/menu covers it.

#include "features/menu/core/Ini.h"
#include "features/menu/core/Json.h"

#include <string>
#include <string_view>

namespace DovahMenu::Core::Combo
{
    inline constexpr std::string_view kDefault = "LB+X";
    inline constexpr std::string_view kOldDefault = "Back+Start";
    inline constexpr std::string_view kMovedKey = "ControllerComboMoved";

    // The values the INI and the page take.
    inline bool Known(std::string_view a_value)
    {
        return a_value == "LB+X" || a_value == "Back+Start" || a_value == "Back+Y" || a_value == "Off";
    }

    // The INI's value, or the default for a missing or unknown one.
    inline std::string Read(const Ini& a_ini)
    {
        const auto value = a_ini.getString("General", "ControllerCombo", kDefault);
        return Known(value) ? value : std::string(kDefault);
    }

    // The combo would open on the same pair as DovahHub's own open chord.
    inline bool Clashes(std::string_view a_combo, bool a_hubOpensOnLbX)
    {
        return a_hubOpensOnLbX && a_combo == "LB+X";
    }

    // Chronicle's settings file (Data\SKSE\Plugins\Chronicle.json) says its pad opener is LB+X: "general":
    // {"controller_combo": "lb+x"}. Its default is lb+y, so a missing or unreadable setting is no clash.
    inline bool ChronicleOpensOnLbX(std::string_view a_json)
    {
        const auto settings = Json::Parse(a_json);
        return settings && settings->isObject() && (*settings)["general"].text("controller_combo") == "lb+x";
    }

    struct Move
    {
        std::string text;      // the INI text to use (and write, when changed)
        bool changed = false;  // text differs from what was read
        bool moved = false;    // ControllerCombo went from Back+Start to LB+X
        bool kept = false;     // Back+Start stayed, because DovahHub's own chord is LB + X; it is tried again next time
    };

    // The comment the old default INI had over ControllerCombo, and the one it gets with the move.
    inline constexpr std::string_view kOldComment = "; The controller combo that opens it: Back+Start, Back+Y or Off.";
    inline constexpr std::string_view kComment = "; The controller combo that opens it: LB+X (hold LB, press X), Back+Start, Back+Y or Off.";

    // Once per INI: Back+Start becomes LB+X and the INI says the move was made. a_hubOpensOnLbX: DovahHub's own controller
    // open chord is LB + X, so the move would only swap one clash for another: Back+Start stays and nothing is marked.
    inline Move MoveOffBackStart(std::string_view a_text, bool a_hubOpensOnLbX)
    {
        Move out{ std::string(a_text) };
        const auto ini = Ini::Parse(a_text);
        if (ini.getBool("General", kMovedKey, false)) {
            return out;
        }
        if (ini.get("General", "ControllerCombo").value_or("") == kOldDefault) {
            if (a_hubOpensOnLbX) {
                out.kept = true;
                return out;
            }
            out.text = Ini::SetValue(out.text, "General", "ControllerCombo", kDefault);
            out.moved = true;
        }
        if (const auto at = out.text.find(kOldComment); at != std::string::npos) {
            out.text.replace(at, kOldComment.size(), kComment);
        }
        out.text = Ini::SetValue(out.text, "General", kMovedKey, "true");
        out.changed = out.text != a_text;
        return out;
    }
}
