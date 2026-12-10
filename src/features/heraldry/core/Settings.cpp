#include "core/Settings.h"

#include "core/Localization.h"

namespace dovah
{
    namespace
    {
        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t')) a_text.remove_prefix(1);
            while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) a_text.remove_suffix(1);
            return a_text;
        }
    }

    std::string Settings::Effective() const
    {
        if (language != kFollow && IsLanguage(language)) return language;
        if (IsLanguage(lastHubLanguage)) return lastHubLanguage;
        return "en";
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
            if (key == "sLanguage" && (value == kFollow || IsLanguage(value))) s.language = value;
            else if (key == "sLastHubLanguage" && IsLanguage(value)) s.lastHubLanguage = value;
            else if (key == "bRuleOfTincture" && (value == "0" || value == "1")) s.rule = value == "1";
            else if (key == "bUnlocks" && (value == "0" || value == "1")) s.unlocks = value == "1";
            else if (key == "bHomeBanners" && (value == "0" || value == "1")) s.homeBanners = value == "1";
            else if (key == "bSelfTest" && (value == "0" || value == "1")) s.selfTest = value == "1";
            else if (key == "sFinish") {
                if (const auto f = heraldry::FinishNamed(value)) s.finish = *f;
            }
        }
        return s;
    }

    std::string Settings::ToIni() const
    {
        return "[General]\r\n"
               "; follow: DovahHub's language. Or one of en, fr, de, it, es, pl, tr, zh-CN, ja, ko.\r\n"
               "sLanguage=" + language + "\r\n"
               "; the last language DovahHub shared, used by follow (written by DovahHeraldry)\r\n"
               "sLastHubLanguage=" + lastHubLanguage + "\r\n"
               "; 1: the Herald tab doesn't offer metal on metal or colour on colour; 0: anything goes\r\n"
               "bRuleOfTincture=" + std::string(rule ? "1" : "0") + "\r\n"
               "bUnlocks=" + std::string(unlocks ? "1" : "0") + "\r\n"
               "; how the arms are painted: enamelPaint, enamel, quiet or flat\r\n"
               "sFinish=" + std::string(heraldry::Name(finish)) + "\r\n"
               "; 1: the design you show hangs on a wall of each home you own; 0: none (any already hung are taken down)\r\n"
               "bHomeBanners=" + std::string(homeBanners ? "1" : "0") + "\r\n"
               "\r\n"
               "[Debug]\r\n"
               "; 1: run the self-test once, a few seconds after the first save you load; it then sets this back to 0. It changes that save: use one you can throw away\r\n"
               "bSelfTest=" + std::string(selfTest ? "1" : "0") + "\r\n";
    }
}
