#include "core/Settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

namespace keepsakes
{
    namespace
    {
        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t')) a_text.remove_prefix(1);
            while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) a_text.remove_suffix(1);
            return a_text;
        }

        bool ReadBool(std::string_view a_value, bool& a_out)
        {
            if (a_value != "0" && a_value != "1") return false;
            a_out = a_value == "1";
            return true;
        }

        bool ReadUInt(std::string_view a_value, std::uint32_t& a_out)
        {
            std::uint32_t v = 0;
            const auto [end, ec] = std::from_chars(a_value.data(), a_value.data() + a_value.size(), v);
            if (ec != std::errc{} || end != a_value.data() + a_value.size()) return false;
            a_out = v;
            return true;
        }

        std::string Bool(bool a_value) { return a_value ? "1" : "0"; }
    }

    std::string_view LanguageCode(std::string_view a_value)
    {
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 22> kNames{ {
            { "en", "en" }, { "fr", "fr" }, { "de", "de" }, { "it", "it" }, { "es", "es" }, { "pl", "pl" }, { "tr", "tr" },
            { "zh-CN", "zh-CN" }, { "ja", "ja" }, { "ko", "ko" },
            // older stored values
            { "zh-Hans", "zh-CN" }, { "English", "en" }, { "French", "fr" }, { "German", "de" }, { "Italian", "it" },
            { "Spanish", "es" }, { "Polish", "pl" }, { "Turkish", "tr" }, { "Chinese", "zh-CN" }, { "Japanese", "ja" },
            { "Korean", "ko" }, { "zh", "zh-CN" },
        } };
        for (const auto& [name, code] : kNames) {
            if (name == a_value) return code;
        }
        return {};
    }

    std::string Settings::Effective() const
    {
        if (language != kFollow && IsLanguage(language)) return language;
        if (IsLanguage(lastHubLanguage)) return lastHubLanguage;
        return "en";
    }

    void Settings::Clamp()
    {
        posterWanted = std::clamp<std::uint32_t>(posterWanted, 100, 100000);
        posterDeadOrAlive = std::clamp<std::uint32_t>(posterDeadOrAlive, posterWanted, 100000);
        lettersPerDay = std::clamp<std::uint32_t>(lettersPerDay, 1, 5);
        lettersPerWeek = std::clamp<std::uint32_t>(lettersPerWeek, lettersPerDay, 21);
        if (language != kFollow && !IsLanguage(language)) language = std::string(kFollow);
        if (!lastHubLanguage.empty() && !IsLanguage(lastHubLanguage)) lastHubLanguage.clear();
    }

    Settings Settings::FromIni(std::string_view a_text)
    {
        Settings s;
        while (!a_text.empty()) {
            const auto end = a_text.find('\n');
            const auto line = Trim(a_text.substr(0, end));
            a_text.remove_prefix(end == std::string_view::npos ? a_text.size() : end + 1);
            const auto eq = line.find('=');
            if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[' || eq == std::string_view::npos) continue;
            const auto key = Trim(line.substr(0, eq));
            const auto value = Trim(line.substr(eq + 1));
            if (key == "bPosters") ReadBool(value, s.posters);
            else if (key == "bTrophies") ReadBool(value, s.trophies);
            else if (key == "bLetters") ReadBool(value, s.letters);
            else if (key == "iWanted") ReadUInt(value, s.posterWanted);
            else if (key == "iDeadOrAlive") ReadUInt(value, s.posterDeadOrAlive);
            else if (key == "iPerDay") ReadUInt(value, s.lettersPerDay);
            else if (key == "iPerWeek") ReadUInt(value, s.lettersPerWeek);
            else if (key == "bWarrantyEveryHorse") ReadBool(value, s.warrantyEveryHorse);
            else if (key == "bSelfTest") ReadBool(value, s.selfTest);
            else if (key == "sLanguage") {
                if (value == kFollow) s.language = std::string(kFollow);
                else if (const auto code = LanguageCode(value); !code.empty()) s.language = std::string(code);
            } else if (key == "sLastHubLanguage") {
                if (const auto code = LanguageCode(value); !code.empty()) s.lastHubLanguage = std::string(code);
            }
        }
        s.Clamp();
        return s;
    }

    std::string Settings::ToIni() const
    {
        return "[General]\r\n"
               "; follow: DovahHub's language. Or one of en, fr, de, it, es, pl, tr, zh-CN, ja, ko.\r\n"
               "sLanguage=" + language + "\r\n"
               "; the last language DovahHub shared, used by follow (written by DovahHub Keepsakes)\r\n"
               "sLastHubLanguage=" + lastHubLanguage + "\r\n"
               "; 1: on, 0: off. Each feature can be turned off on its own.\r\n"
               "bPosters=" + Bool(posters) + "\r\n"
               "bTrophies=" + Bool(trophies) + "\r\n"
               "bLetters=" + Bool(letters) + "\r\n"
               "\r\n[Posters]\r\n"
               "; the bounty in a hold that puts up \"Wanted\" posters, and \"Wanted, dead or alive\" (100 to 100000)\r\n"
               "iWanted=" + std::to_string(posterWanted) + "\r\n"
               "iDeadOrAlive=" + std::to_string(posterDeadOrAlive) + "\r\n"
               "\r\n[Letters]\r\n"
               "; at most this many letters a game day (1 to 5) and a game week (up to 21)\r\n"
               "iPerDay=" + std::to_string(lettersPerDay) + "\r\n"
               "iPerWeek=" + std::to_string(lettersPerWeek) + "\r\n"
               "; 1: the stablemaster's warranty letter after every horse you buy; 0: once a playthrough\r\n"
               "bWarrantyEveryHorse=" + Bool(warrantyEveryHorse) + "\r\n"
               "\r\n[Debug]\r\n"
               "; 1: the self-test runs once, ten seconds after the first save loads, and changes that save: use one you can throw\r\n"
               "; away. Chronicle's /keepsakes selftest starts it too. Its lines (SELFTEST ...) go to DovahHubKeepsakes.log.\r\n"
               "bSelfTest=" + Bool(selfTest) + "\r\n";
    }
}
