#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

// The plugin's words (the Character row, the settings), from the same catalogue as the page
// (tools/localization/catalog.txt, built into Translations.inc).
namespace dovah
{
    inline constexpr std::array<std::string_view, 10> kLanguageCodes{ "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" };
    // each language's name in its own language, for the Language setting
    inline constexpr std::array<std::string_view, 10> kLanguageNames{ "English", "Fran\xc3\xa7" "ais", "Deutsch", "Italiano", "Espa\xc3\xb1ol", "Polski",
        "T\xc3\xbcrk\xc3\xa7" "e", "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4" };

    bool IsLanguage(std::string_view a_code);

    // the key's text in the language; the key itself (English) for an unknown key or language
    std::string_view Translate(std::string_view a_key, std::string_view a_language);

    // DHR-63: DovahHeraldry is a DovahHub add-on. Without DovahHub it says this once a session in game.
    inline constexpr std::string_view kHubMissing = "DovahHeraldry's editor and settings need DovahHub, which isn't installed. Your arms still show on what you wear and on your banners.";
    // the notice in the language, when DovahHub wasn't found and it isn't said yet this session; otherwise nullopt
    std::optional<std::string> HubMissingNotice(bool a_hubFound, bool a_said, std::string_view a_language);
}
