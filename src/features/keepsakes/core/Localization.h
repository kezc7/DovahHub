#pragma once

#include <array>
#include <string>
#include <string_view>

// The plugin's words (settings, notices, section rows), from the same catalogue as the page
// (tools/localization/catalog.txt, built into Translations.inc). After DovahHeraldry's src/core/Localization.h.
namespace keepsakes
{
    inline constexpr std::array<std::string_view, 10> kLanguageCodes{ "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" };
    // each language's name in its own language, for the Language setting
    inline constexpr std::array<std::string_view, 10> kLanguageNames{ "English", "Fran\xc3\xa7" "ais", "Deutsch", "Italiano", "Espa\xc3\xb1ol", "Polski",
        "T\xc3\xbcrk\xc3\xa7" "e", "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4" };

    // the key's text in the language; the key itself (English) for an unknown key or language. A key may carry a
    // context after '#' ("Wanted#woman") where another language needs a different word: English shows what's before it.
    std::string_view Translate(std::string_view a_key, std::string_view a_language);

    // Translate, then {0}, {1}, ... replaced by the arguments in order
    std::string Format(std::string_view a_key, std::string_view a_language, std::initializer_list<std::string_view> a_args);

    // true when the catalogue has the key (for tests and the coverage of computed keys)
    bool HasKey(std::string_view a_key);
}
