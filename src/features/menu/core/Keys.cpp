#include "features/menu/core/Keys.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace DovahMenu::Core::Keys
{
    namespace
    {
        struct Named
        {
            std::uint32_t code;
            const char* name;
        };

        // The first name for a code is the display name.
        constexpr std::array kNames{
            Named{ 0x01, "Escape" }, Named{ 0x01, "Esc" },
            Named{ 0x02, "1" }, Named{ 0x03, "2" }, Named{ 0x04, "3" }, Named{ 0x05, "4" }, Named{ 0x06, "5" },
            Named{ 0x07, "6" }, Named{ 0x08, "7" }, Named{ 0x09, "8" }, Named{ 0x0A, "9" }, Named{ 0x0B, "0" },
            Named{ 0x0C, "Minus" }, Named{ 0x0C, "-" }, Named{ 0x0D, "Equals" }, Named{ 0x0D, "=" },
            Named{ 0x0E, "Backspace" }, Named{ 0x0F, "Tab" },
            Named{ 0x10, "Q" }, Named{ 0x11, "W" }, Named{ 0x12, "E" }, Named{ 0x13, "R" }, Named{ 0x14, "T" },
            Named{ 0x15, "Y" }, Named{ 0x16, "U" }, Named{ 0x17, "I" }, Named{ 0x18, "O" }, Named{ 0x19, "P" },
            Named{ 0x1A, "LeftBracket" }, Named{ 0x1A, "[" }, Named{ 0x1B, "RightBracket" }, Named{ 0x1B, "]" },
            Named{ 0x1C, "Enter" }, Named{ 0x1C, "Return" }, Named{ 0x1D, "LeftControl" }, Named{ 0x1D, "LCtrl" },
            Named{ 0x1E, "A" }, Named{ 0x1F, "S" }, Named{ 0x20, "D" }, Named{ 0x21, "F" }, Named{ 0x22, "G" },
            Named{ 0x23, "H" }, Named{ 0x24, "J" }, Named{ 0x25, "K" }, Named{ 0x26, "L" },
            Named{ 0x27, "Semicolon" }, Named{ 0x27, ";" }, Named{ 0x28, "Apostrophe" }, Named{ 0x28, "'" },
            Named{ 0x29, "Grave" }, Named{ 0x29, "Tilde" }, Named{ 0x29, "`" },
            Named{ 0x2A, "LeftShift" }, Named{ 0x2A, "LShift" }, Named{ 0x2B, "Backslash" }, Named{ 0x2B, "\\" },
            Named{ 0x2C, "Z" }, Named{ 0x2D, "X" }, Named{ 0x2E, "C" }, Named{ 0x2F, "V" }, Named{ 0x30, "B" },
            Named{ 0x31, "N" }, Named{ 0x32, "M" },
            Named{ 0x33, "Comma" }, Named{ 0x33, "," }, Named{ 0x34, "Period" }, Named{ 0x34, "." },
            Named{ 0x35, "Slash" }, Named{ 0x35, "/" }, Named{ 0x36, "RightShift" }, Named{ 0x36, "RShift" },
            Named{ 0x37, "NumpadMultiply" }, Named{ 0x38, "LeftAlt" }, Named{ 0x38, "LAlt" }, Named{ 0x39, "Space" },
            Named{ 0x3A, "CapsLock" },
            Named{ 0x3B, "F1" }, Named{ 0x3C, "F2" }, Named{ 0x3D, "F3" }, Named{ 0x3E, "F4" }, Named{ 0x3F, "F5" },
            Named{ 0x40, "F6" }, Named{ 0x41, "F7" }, Named{ 0x42, "F8" }, Named{ 0x43, "F9" }, Named{ 0x44, "F10" },
            Named{ 0x45, "NumLock" }, Named{ 0x46, "ScrollLock" },
            Named{ 0x47, "Numpad7" }, Named{ 0x48, "Numpad8" }, Named{ 0x49, "Numpad9" }, Named{ 0x4A, "NumpadMinus" },
            Named{ 0x4B, "Numpad4" }, Named{ 0x4C, "Numpad5" }, Named{ 0x4D, "Numpad6" }, Named{ 0x4E, "NumpadPlus" },
            Named{ 0x4F, "Numpad1" }, Named{ 0x50, "Numpad2" }, Named{ 0x51, "Numpad3" }, Named{ 0x52, "Numpad0" },
            Named{ 0x53, "NumpadPeriod" }, Named{ 0x53, "NumpadDecimal" },
            Named{ 0x57, "F11" }, Named{ 0x58, "F12" },
            Named{ 0x64, "F13" }, Named{ 0x65, "F14" }, Named{ 0x66, "F15" },
            Named{ 0x9C, "NumpadEnter" }, Named{ 0x9D, "RightControl" }, Named{ 0x9D, "RCtrl" },
            Named{ 0xB5, "NumpadDivide" }, Named{ 0xB7, "PrintScreen" }, Named{ 0xB8, "RightAlt" }, Named{ 0xB8, "RAlt" },
            Named{ 0xC5, "Pause" }, Named{ 0xC7, "Home" }, Named{ 0xC8, "Up" }, Named{ 0xC9, "PageUp" },
            Named{ 0xCB, "Left" }, Named{ 0xCD, "Right" }, Named{ 0xCF, "End" }, Named{ 0xD0, "Down" },
            Named{ 0xD1, "PageDown" }, Named{ 0xD2, "Insert" }, Named{ 0xD3, "Delete" },
            Named{ 0xDB, "LeftWindows" }, Named{ 0xDC, "RightWindows" }, Named{ 0xDD, "Menu" },
        };

        bool equalsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs)
        {
            return a_lhs.size() == a_rhs.size() &&
                   std::equal(a_lhs.begin(), a_lhs.end(), a_rhs.begin(), [](char a, char b) {
                       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                   });
        }

        std::string_view trim(std::string_view a_text)
        {
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) {
                a_text.remove_prefix(1);
            }
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
                a_text.remove_suffix(1);
            }
            return a_text;
        }
    }

    std::optional<std::uint32_t> FromName(std::string_view a_name)
    {
        const auto name = trim(a_name);
        if (name.empty() || equalsIgnoreCase(name, "none") || equalsIgnoreCase(name, "off")) {
            return std::nullopt;
        }
        for (const auto& entry : kNames) {
            if (equalsIgnoreCase(name, entry.name)) {
                return entry.code;
            }
        }
        // A number: decimal ("199") or hex ("0xC7").
        const std::string text(name.size() > 4 && equalsIgnoreCase(name.substr(0, 4), "Key ") ? name.substr(4) : name);
        char* end = nullptr;
        // DMN-54: decimal unless it starts with 0x, so a zero-padded "057" is 57 (Space), not octal 47.
        const bool hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
        const unsigned long value = std::strtoul(text.c_str(), &end, hex ? 16 : 10);
        if (end && *end == '\0' && value > 0 && value < 0x100) {
            return static_cast<std::uint32_t>(value);
        }
        return std::nullopt;
    }

    std::string ToName(std::uint32_t a_scancode)
    {
        for (const auto& entry : kNames) {
            if (entry.code == a_scancode) {
                return entry.name;
            }
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "Key 0x%02X", a_scancode);
        return buf;
    }

    namespace
    {
        // The short modifier spellings people write in INIs.
        std::optional<std::uint32_t> ModifierFromName(std::string_view a_name)
        {
            const auto name = trim(a_name);
            if (equalsIgnoreCase(name, "Shift")) {
                return 0x2A;
            }
            if (equalsIgnoreCase(name, "Ctrl") || equalsIgnoreCase(name, "Control")) {
                return 0x1D;
            }
            if (equalsIgnoreCase(name, "Alt")) {
                return 0x38;
            }
            return FromName(name);
        }

        const char* ModifierName(std::uint32_t a_code)
        {
            switch (a_code) {
            case 0x2A: return "Shift";
            case 0x1D: return "Ctrl";
            case 0x38: return "Alt";
            default: return nullptr;
            }
        }
    }

    std::optional<Chord> ParseChord(std::string_view a_text)
    {
        const auto text = trim(a_text);
        if (text.empty()) {
            return std::nullopt;
        }
        // A lone "+" (or "Shift++") names the plus key itself; split on the other pluses.
        std::vector<std::string_view> parts;
        std::size_t start = 0;
        while (start < text.size()) {
            std::size_t plus = text.find('+', start);
            if (plus == start) {  // the part is the '+' character
                plus = text.find('+', start + 1);
            }
            if (plus == std::string_view::npos) {
                parts.push_back(text.substr(start));
                break;
            }
            parts.push_back(text.substr(start, plus - start));
            start = plus + 1;
        }
        if (parts.empty()) {
            return std::nullopt;
        }
        Chord chord;
        const auto key = FromName(parts.back());
        if (!key) {
            return std::nullopt;
        }
        chord.key = *key;
        for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
            const auto modifier = ModifierFromName(parts[i]);
            if (!modifier) {
                return std::nullopt;
            }
            chord.modifiers.push_back(*modifier);
        }
        return chord;
    }

    std::string ChordName(const Chord& a_chord)
    {
        if (a_chord.empty()) {
            return {};
        }
        std::string out;
        for (const auto modifier : a_chord.modifiers) {
            const char* name = ModifierName(modifier);
            out += name ? name : ToName(modifier);
            out += '+';
        }
        out += ToName(a_chord.key);
        return out;
    }
    bool SameKey(const Chord& a_left, const Chord& a_right)
    {
        if (a_left.empty() || a_right.empty() || a_left.key != a_right.key) {
            return false;
        }
        // Right Shift/Ctrl/Alt -> left: mods that check "Shift" (VK_SHIFT) take either.
        const auto side = [](std::uint32_t a_code) -> std::uint32_t {
            switch (a_code) {
            case 0x36: return 0x2A;  // RightShift
            case 0x9D: return 0x1D;  // RightCtrl
            case 0xB8: return 0x38;  // RightAlt
            default: return a_code;
            }
        };
        const auto set = [&](const Chord& a_chord) {
            std::vector<std::uint32_t> out;
            for (const auto code : a_chord.modifiers) {
                out.push_back(side(code));
            }
            std::sort(out.begin(), out.end());
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        };
        return set(a_left) == set(a_right);
    }
}
