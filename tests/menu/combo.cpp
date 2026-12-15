// DHUB-253: DovahHub-Menu.ini's ControllerCombo (core/ComboSetting.h): LB+X is the default, an old Back+Start moves to it
// once, a combo chosen afterwards stays, and LB+X never shares DovahHub's own open chord.
#include "features/menu/core/ComboSetting.h"

#include <cstdio>
#include <string>

int RunComboSettingTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL combo setting: %s\n", label);
        }
    };
    const auto combo = [](const std::string& a_text) { return Combo::Read(Ini::Parse(a_text)); };
    const auto moved = [](const std::string& a_text) { return Ini::Parse(a_text).getBool("General", Combo::kMovedKey, false); };

    check(Combo::Known("LB+X") && Combo::Known("Back+Start") && Combo::Known("Back+Y") && Combo::Known("Off"), "the four values are known");
    check(!Combo::Known("lb+x") && !Combo::Known("LB+Y") && !Combo::Known(""), "nothing else is");
    check(combo("[General]\r\nHotkey=Home\r\n") == "LB+X", "a missing combo is LB+X");
    check(combo("[General]\r\nControllerCombo=Start+Back\r\n") == "LB+X", "an unknown combo is LB+X");
    check(combo("[General]\r\nControllerCombo=Back+Y\r\n") == "Back+Y", "a known combo is kept");

    // The player's QA INI: the old default INI, Back+Start.
    const std::string old =
        "; DovahMenu settings. Edit while the game is closed.\r\n"
        "\r\n"
        "[General]\r\n"
        "Hotkey=Home\r\n"
        "; The controller combo that opens it: Back+Start, Back+Y or Off.\r\n"
        "ControllerCombo=Back+Start\r\n"
        "\r\n"
        "[Debug]\r\n"
        "SelfTest=false\r\n";
    const auto first = Combo::MoveOffBackStart(old, false);
    check(first.changed && first.moved && !first.kept, "Back+Start moves");
    check(combo(first.text) == "LB+X", "to LB+X");
    check(moved(first.text), "and the INI says the move was made");
    check(first.text.find(std::string(Combo::kComment) + "\r\n") != std::string::npos && first.text.find(Combo::kOldComment) == std::string::npos,
          "the comment over it names LB+X");
    check(first.text.find("Hotkey=Home\r\n") != std::string::npos && first.text.find("[Debug]\r\nSelfTest=false\r\n") != std::string::npos,
          "the rest of the file is as it was");
    bool crlf = first.text.find("\r\r") == std::string::npos;
    for (std::size_t at = first.text.find('\n'); at != std::string::npos; at = first.text.find('\n', at + 1)) {
        crlf = crlf && at > 0 && first.text[at - 1] == '\r';
    }
    check(crlf, "CRLF is kept");

    const auto again = Combo::MoveOffBackStart(first.text, false);
    check(!again.changed && !again.moved && again.text == first.text, "a second load moves nothing");

    // The player chooses Back+Start again on the page (Settings::Apply writes ControllerCombo only): it stays.
    const auto chosen = Ini::SetValue(first.text, "General", "ControllerCombo", "Back+Start");
    const auto later = Combo::MoveOffBackStart(chosen, false);
    check(!later.changed && !later.moved && combo(later.text) == "Back+Start", "Back+Start chosen after the move stays");

    // Other combos are left as they are, and marked, so a later Back+Start is never moved.
    const auto backY = Combo::MoveOffBackStart("[General]\r\nControllerCombo=Back+Y\r\n", false);
    check(backY.changed && !backY.moved && combo(backY.text) == "Back+Y" && moved(backY.text), "Back+Y stays, and is marked");
    const auto off = Combo::MoveOffBackStart("[General]\r\nControllerCombo=Off\r\n", false);
    check(!off.moved && combo(off.text) == "Off" && moved(off.text), "Off stays, and is marked");
    const auto none = Combo::MoveOffBackStart("[General]\r\nHotkey=End\r\n", false);
    check(!none.moved && combo(none.text) == "LB+X" && moved(none.text), "no combo line: the default, marked");

    // DovahHub's own chord is LB + X: Back+Start stays and nothing is marked, so the move is tried at the next start.
    const auto blocked = Combo::MoveOffBackStart(old, true);
    check(blocked.kept && !blocked.moved && !blocked.changed && blocked.text == old, "Back+Start stays while DovahHub opens on LB + X");
    check(Combo::MoveOffBackStart(blocked.text, false).moved, "and moves once DovahHub opens on something else");

    // A new INI (Settings.cpp's defaults) already says LB+X and carries the mark.
    const std::string fresh = "[General]\r\nControllerCombo=LB+X\r\nControllerComboMoved=true\r\n";
    check(!Combo::MoveOffBackStart(fresh, false).changed, "a new INI needs no move");

    check(Combo::Clashes("LB+X", true) && !Combo::Clashes("LB+X", false), "LB+X clashes only with DovahHub's LB + X");
    check(!Combo::Clashes("Back+Start", true) && !Combo::Clashes("Off", true), "other combos never clash");

    // Chronicle.json: its pad opener, "general": {"controller_combo": ...}.
    check(Combo::ChronicleOpensOnLbX(R"({"general": {"controller_combo": "lb+x", "language": "en"}})"), "Chronicle on lb+x is seen");
    check(!Combo::ChronicleOpensOnLbX(R"({"general": {"controller_combo": "lb+y"}})"), "its default lb+y is no clash");
    check(!Combo::ChronicleOpensOnLbX(R"({"general": {}})") && !Combo::ChronicleOpensOnLbX(""), "no setting, or no file, is no clash");
    check(!Combo::ChronicleOpensOnLbX("{not json") && !Combo::ChronicleOpensOnLbX(R"({"general": "lb+x"})"), "a broken file is no clash");

    if (!failures) {
        std::printf("PASS combo setting: LB+X by default, Back+Start moved once, no clash with DovahHub's chord\n");
    }
    return failures;
}
