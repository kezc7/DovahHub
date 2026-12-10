#include "core/Localization.h"

#include <algorithm>

namespace dovah
{
    namespace
    {
        struct Translation
        {
            std::string_view                  key;
            std::array<std::string_view, 10> text;
        };
#include "core/Translations.inc"
    }

    bool IsLanguage(std::string_view a_code) { return std::ranges::find(kLanguageCodes, a_code) != kLanguageCodes.end(); }

    std::string_view Translate(std::string_view a_key, std::string_view a_language)
    {
        const auto lang = std::ranges::find(kLanguageCodes, a_language);
        if (lang == kLanguageCodes.end()) return a_key;
        const auto column = static_cast<std::size_t>(lang - kLanguageCodes.begin());
        for (const auto& row : kTranslations)
            if (row.key == a_key) return row.text[column];
        return a_key;
    }

    std::optional<std::string> HubMissingNotice(bool a_hubFound, bool a_said, std::string_view a_language)
    {
        if (a_hubFound || a_said) return std::nullopt;
        return std::string(Translate(kHubMissing, a_language));
    }
}
