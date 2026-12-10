#pragma once

#include <filesystem>
#include <string>

namespace dovah
{
    // DHR-74: a path as UTF-8 text, for the log. path::string() converts to the system's code page and throws when a
    // character has no place in it (a game folder or a Windows user name in another script than the system's), and
    // that would end the game. Files are opened with the path itself, never with text made from it.
    inline std::string PathText(const std::filesystem::path& a_path)
    {
        try {
            const auto text = a_path.u8string();
            return std::string(text.begin(), text.end());
        } catch (const std::exception&) {
            // not even UTF-8 (a broken UTF-16 name): the path in ASCII, with ? for each character that isn't
            std::string text;
            for (const wchar_t c : a_path.native()) text += c < 0x80 ? static_cast<char>(c) : '?';
            return text;
        }
    }
}
