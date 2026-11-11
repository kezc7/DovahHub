#pragma once
// DHUB-76: DovahHub.ini's [Debug] section: bSelfTest (DHUB-74) and LockTracer. Read wherever they sit in the file (the
// reader ignores sections, so a LockTracer from before 0.98.1, under another heading, still counts) and always written
// back under [Debug], so saving settings never drops one. No game types: tests/debug-settings.cpp checks the round trip.
#include <algorithm>
#include <cctype>
#include <istream>
#include <string>
#include <string_view>

namespace DovahHub::DebugSettings
{
    struct Values
    {
        bool selfTest = false;    // Settings > Diagnostics shows Run self-test
        bool lockTracer = false;  // trace LockForRead at startup (read before the rest of the settings)
        bool operator==(const Values&) const = default;
    };

    inline std::string_view Trim(std::string_view a_text)
    {
        while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) a_text.remove_prefix(1);
        while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) a_text.remove_suffix(1);
        return a_text;
    }

    inline std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    enum class Read { NotOurs, Ok, BadValue };

    // One key=value of the file. Keys any case; values 1/0 or true/false (any case). A bad value keeps the default.
    inline Read ReadKey(std::string_view a_key, std::string_view a_value, Values& a_out)
    {
        const auto key = Lower(Trim(a_key));
        bool* target = key == "bselftest" ? &a_out.selfTest : key == "locktracer" ? &a_out.lockTracer : nullptr;
        if (!target) return Read::NotOurs;
        const auto value = Lower(Trim(a_value));
        if (value == "1" || value == "true") {
            *target = true;
        } else if (value == "0" || value == "false") {
            *target = false;
        } else {
            return Read::BadValue;
        }
        return Read::Ok;
    }

    // The whole file, for LockTracer before the rest of the settings are read.
    inline Values ReadFile(std::istream& a_file)
    {
        Values out;
        std::string line;
        while (std::getline(a_file, line)) {
            const auto text = Trim(line);
            if (text.empty() || text.front() == ';' || text.front() == '#' || text.front() == '[') continue;
            const auto equals = text.find('=');
            if (equals != std::string_view::npos) ReadKey(text.substr(0, equals), text.substr(equals + 1), out);
        }
        return out;
    }

    // The section as SaveSettings writes it.
    inline std::string Section(const Values& a_values)
    {
        return std::string("[Debug]\n") +
               "; 1: Settings > Diagnostics shows Run self-test, which changes the save it runs on. For testing only\n" +
               "bSelfTest=" + (a_values.selfTest ? "1" : "0") + "\n" +
               "; 1: log who holds the game's read locks, for tracking down a freeze. Slower; for testing only\n" +
               "LockTracer=" + (a_values.lockTracer ? "1" : "0") + "\n";
    }
}
