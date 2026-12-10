#include "core/Localization.h"

#include <algorithm>

namespace keepsakes
{
    namespace
    {
        struct Translation
        {
            std::string_view                  key;
            std::array<std::string_view, 10> text;
        };
#include "core/Translations.inc"

        const Translation* Find(std::string_view a_key)
        {
            for (const auto& row : kTranslations)
                if (row.key == a_key) return &row;
            return nullptr;
        }
    }

    std::string_view Translate(std::string_view a_key, std::string_view a_language)
    {
        const auto lang = std::ranges::find(kLanguageCodes, a_language);
        if (lang == kLanguageCodes.end()) return a_key.substr(0, a_key.find('#'));  // DKS-52: English, its context dropped
        const auto* row = Find(a_key);
        const auto  column = static_cast<std::size_t>(lang - kLanguageCodes.begin());
        if (row && column != 0) return row->text[column];
        // English is the key itself, less any context after '#' ("Wanted#woman": a key of its own where another
        // language needs a different word, the same English)
        return a_key.substr(0, a_key.find('#'));
    }

    std::string Format(std::string_view a_key, std::string_view a_language, std::initializer_list<std::string_view> a_args)
    {
        // DKS-52: one pass over the text, so a "{1}" inside the first argument (a name, the player's own words) stays
        // as it is rather than being filled in turn
        const auto  text = Translate(a_key, a_language);
        const auto* args = a_args.begin();
        std::string out;
        out.reserve(text.size());
        for (std::size_t at = 0; at < text.size();) {
            if (text[at] == '{') {
                const auto close = text.find('}', at + 1);
                std::size_t index = 0;
                bool        number = close != std::string_view::npos && close > at + 1 && close - at <= 4;
                for (std::size_t i = at + 1; number && i < close; ++i) {
                    if (text[i] < '0' || text[i] > '9') number = false;
                    else index = index * 10 + static_cast<std::size_t>(text[i] - '0');
                }
                if (number && index < a_args.size()) {
                    out += args[index];
                    at = close + 1;
                    continue;
                }
            }
            out += text[at++];
        }
        return out;
    }

    bool HasKey(std::string_view a_key) { return Find(a_key) != nullptr; }
}
