#include "Localization.h"

#include "third_party/nlohmann/json.hpp"

#include "Catalogue.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <map>
#include <regex>
#include <string>

namespace dovah::core
{
    namespace
    {
        using json = nlohmann::json;

        [[nodiscard]] std::string_view Trim(std::string_view value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            const auto last = value.find_last_not_of(" \t\r\n");
            return first == std::string_view::npos ? std::string_view{} : value.substr(first, last - first + 1);
        }

        [[nodiscard]] std::string Lower(std::string_view value)
        {
            std::string result(Trim(value));
            std::ranges::transform(result, result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return result;
        }

        struct Catalogue
        {
            std::array<std::map<std::string, std::string, std::less<>>, kLanguages.size()> text;
            bool loaded{ true };
        };

        const Catalogue& Strings()
        {
            static const Catalogue catalogue = [] {
                Catalogue result;
                for (const auto& [code, source] : kCatalogueSources) {
                    const auto language = std::ranges::find(kLanguages, ParseLanguage(code));
                    const auto parsed = json::parse(source, nullptr, false);
                    if (!parsed.is_object()) {
                        result.loaded = false;
                        continue;
                    }
                    auto& table = result.text[static_cast<std::size_t>(language - kLanguages.begin())];
                    for (const auto& [key, value] : parsed.items()) {
                        if (value.is_string()) table.emplace(key, value.get<std::string>());
                    }
                }
                return result;
            }();
            return catalogue;
        }

        [[nodiscard]] std::string Ordinal(int day)
        {
            switch (day) {
            case 1:
            case 21:
            case 31: return std::format("{}st", day);
            case 2:
            case 22: return std::format("{}nd", day);
            case 3:
            case 23: return std::format("{}rd", day);
            default: return std::format("{}th", day);
            }
        }

        [[nodiscard]] int Number(const std::string& text)
        {
            int value = 0;
            std::from_chars(text.data(), text.data() + text.size(), value);
            return value;
        }

        // the month in any language's catalogue, 1 to 12, or 0
        [[nodiscard]] int MonthNumber(std::string_view name)
        {
            const auto wanted = Lower(name);
            for (const auto& table : Strings().text) {
                for (int month = 1; month <= 12; ++month) {
                    const auto it = table.find(std::format("month.{}", month));
                    if (it != table.end() && Lower(it->second) == wanted) return month;
                }
            }
            return 0;
        }

        void LocalizeDates(json& node, Language language)
        {
            if (node.is_object()) {
                for (auto& [key, value] : node.items()) {
                    if (key == "date" && value.is_string()) value = LocalDate(value.get<std::string>(), language);
                    else LocalizeDates(value, language);
                }
            } else if (node.is_array()) {
                for (auto& value : node) LocalizeDates(value, language);
            }
        }
    }

    Language ParseLanguage(std::string_view value) noexcept
    {
        const auto lower = Lower(value);
        if (lower == "zh-hans" || lower == "zh_cn" || lower == "simplified chinese") return Language::ChineseSimplified;
        for (const auto language : kLanguages) {
            if (Lower(LanguageCode(language)) == lower || Lower(LanguageName(language)) == lower) return language;
        }
        return Language::English;
    }

    std::string_view LanguageCodeToWriteBack(std::string_view stored) noexcept
    {
        const auto trimmed = Trim(stored);
        if (trimmed.empty()) return {};
        const auto language = ParseLanguage(trimmed);
        if (language == Language::English && Lower(trimmed) != "en" && Lower(trimmed) != "english") return {};
        return trimmed == LanguageCode(language) ? std::string_view{} : LanguageCode(language);
    }

    std::string_view Text(Language language, std::string_view key) noexcept
    {
        const auto& strings = Strings().text;
        const auto& table = strings[static_cast<std::size_t>(language)];
        if (const auto it = table.find(key); it != table.end()) return it->second;
        const auto& english = strings[0];
        if (const auto it = english.find(key); it != english.end()) return it->second;
        return key;
    }

    std::string Fill(std::string_view pattern, std::initializer_list<std::string_view> values)
    {
        std::string result;
        result.reserve(pattern.size());
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            if (pattern[i] == '{') {
                const auto close = pattern.find('}', i);
                std::size_t index = 0;
                const auto digits = close == std::string_view::npos ? std::string_view{} : pattern.substr(i + 1, close - i - 1);
                const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), index);
                if (!digits.empty() && error == std::errc{} && end == digits.data() + digits.size() && index < values.size()) {
                    result += values.begin()[index];
                    i = close;
                    continue;
                }
            }
            result += pattern[i];
        }
        return result;
    }

    std::string TextJson(Language language, std::string_view prefix)
    {
        json text = json::object();
        for (const auto& [key, value] : Strings().text[0]) {
            if (key.starts_with(prefix)) text[key] = std::string(Text(language, key));
        }
        return text.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    bool CatalogueLoaded() noexcept
    {
        return Strings().loaded;
    }

    std::string StoredDate(int year, int month, int day)
    {
        return std::format("4E{}-{:02}-{:02}", year, month, day);
    }

    std::string LocalDate(std::string_view stored, Language language)
    {
        static const std::regex kStored(R"(^4E(\d+)-(\d\d)-(\d\d)$)");
        // how 0.3.x stored it
        static const std::regex kGameText(R"(^(\d+)\D*\s+of\s+(.+),\s*4E\s+(\d+)$)");
        const std::string text(Trim(stored));
        std::smatch match;
        int year = 0;
        int month = 0;
        int day = 0;
        if (std::regex_match(text, match, kStored)) {
            year = Number(match[1].str());
            month = Number(match[2].str());
            day = Number(match[3].str());
        } else if (std::regex_match(text, match, kGameText)) {
            day = Number(match[1].str());
            month = MonthNumber(match[2].str());
            year = Number(match[3].str());
        }
        if (month < 1 || month > 12 || day < 1 || day > 31) return text;
        const auto dayText = language == Language::English ? Ordinal(day) : std::to_string(day);
        const auto monthName = Text(language, std::format("month.{}", month));
        return Fill(Text(language, "date.format"), { dayText, monthName, std::to_string(year) });
    }

    std::string LocalizeSnapshot(std::string_view snapshot, Language language)
    {
        auto root = json::parse(snapshot, nullptr, false);
        if (!root.is_object()) return std::string(snapshot);
        LocalizeDates(root, language);
        root["language"] = std::string(LanguageCode(language));
        root["text"] = json::parse(TextJson(language, "page."));
        return root.dump(-1, ' ', false, json::error_handler_t::replace);
    }
}
