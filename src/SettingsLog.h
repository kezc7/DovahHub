#pragma once

// DHUB-135 (TEAM-RULES, 17 Nov): every setting is logged once per save, with its old and new value. One line for each
// change made from a page: "DovahHub: setting Theme: skyrim -> skyrim-red", "(unchanged)" when the save changed nothing,
// "(save failed)" when DovahHub.ini couldn't be written. Pure, so the native tests hold it.

#include <string>
#include <string_view>

namespace DovahHub::SettingsLog
{
    inline const char* OnOff(bool a_on) { return a_on ? "on" : "off"; }

    inline std::string Line(std::string_view a_name, std::string_view a_before, std::string_view a_after, bool a_saved)
    {
        std::string line = "DovahHub: setting ";
        line.append(a_name);
        line.append(": ");
        if (a_before == a_after) {
            line.append(a_after);
            line.append(" (unchanged)");
        } else {
            line.append(a_before.empty() ? std::string_view("(none)") : a_before);
            line.append(" -> ");
            line.append(a_after.empty() ? std::string_view("(none)") : a_after);
        }
        if (!a_saved) {
            line.append(" (save failed)");
        }
        return line;
    }

    inline std::string Line(std::string_view a_name, bool a_before, bool a_after, bool a_saved)
    {
        return Line(a_name, std::string_view(OnOff(a_before)), std::string_view(OnOff(a_after)), a_saved);
    }

    // Text given as string literals: without this, a literal would take the on/off form above (a pointer converts to
    // bool more readily than to std::string_view).
    inline std::string Line(std::string_view a_name, const char* a_before, const char* a_after, bool a_saved)
    {
        return Line(a_name, std::string_view(a_before ? a_before : ""), std::string_view(a_after ? a_after : ""), a_saved);
    }
}
