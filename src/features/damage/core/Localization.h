#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace dovah::core
{
    // The suite's ten languages. Text comes from locales/<code>.json, built into the DLL.
    enum class Language : std::uint8_t
    {
        English,
        French,
        German,
        Italian,
        Spanish,
        Polish,
        Turkish,
        ChineseSimplified,
        Japanese,
        Korean
    };

    inline constexpr std::array<Language, 10> kLanguages{ {
        Language::English,
        Language::French,
        Language::German,
        Language::Italian,
        Language::Spanish,
        Language::Polish,
        Language::Turkish,
        Language::ChineseSimplified,
        Language::Japanese,
        Language::Korean,
    } };

    // the suite's language codes, which is what's stored
    [[nodiscard]] constexpr std::string_view LanguageCode(Language language) noexcept
    {
        switch (language) {
        case Language::French: return "fr";
        case Language::German: return "de";
        case Language::Italian: return "it";
        case Language::Spanish: return "es";
        case Language::Polish: return "pl";
        case Language::Turkish: return "tr";
        case Language::ChineseSimplified: return "zh-CN";
        case Language::Japanese: return "ja";
        case Language::Korean: return "ko";
        case Language::English:
        default: return "en";
        }
    }

    // what 0.3.2-beta stored
    [[nodiscard]] constexpr std::string_view LanguageName(Language language) noexcept
    {
        switch (language) {
        case Language::French: return "French";
        case Language::German: return "German";
        case Language::Italian: return "Italian";
        case Language::Spanish: return "Spanish";
        case Language::Polish: return "Polish";
        case Language::Turkish: return "Turkish";
        case Language::ChineseSimplified: return "Chinese";
        case Language::Japanese: return "Japanese";
        case Language::Korean: return "Korean";
        case Language::English:
        default: return "English";
        }
    }

    // the Language setting's choices, each in its own language as DovahHub lists them
    [[nodiscard]] constexpr std::string_view NativeName(Language language) noexcept
    {
        switch (language) {
        case Language::French: return "Français";
        case Language::German: return "Deutsch";
        case Language::Italian: return "Italiano";
        case Language::Spanish: return "Español";
        case Language::Polish: return "Polski";
        case Language::Turkish: return "Türkçe";
        case Language::ChineseSimplified: return "简体中文";
        case Language::Japanese: return "日本語";
        case Language::Korean: return "한국어";
        case Language::English:
        default: return "English";
        }
    }

    // The overlay font for the labels. Empty is the game's own $EverywhereBoldFont, which can only draw
    // A-Z and the Latin-1 capitals in every font it can be mapped to; the rest use a small font built into
    // DovahDamage.swf (scaleform/fonts, made by tools/label_fonts.py).
    [[nodiscard]] constexpr std::string_view LabelFont(Language language) noexcept
    {
        switch (language) {
        case Language::Polish:
        case Language::Turkish: return "DovahDamage Latin";
        case Language::ChineseSimplified: return "DovahDamage SC";
        case Language::Japanese: return "DovahDamage JP";
        case Language::Korean: return "DovahDamage KR";
        default: return {};
        }
    }

    // a code, an English name or zh-Hans, any case; anything else is English
    [[nodiscard]] Language ParseLanguage(std::string_view value) noexcept;
    // the code to store in place of an older value, or empty when the value can stay as it is
    [[nodiscard]] std::string_view LanguageCodeToWriteBack(std::string_view stored) noexcept;

    // The text for a key, in English when the language has none, or the key itself when English has none
    // either (the coverage script makes sure neither happens in a build).
    [[nodiscard]] std::string_view Text(Language language, std::string_view key) noexcept;
    // {0}, {1}... replaced in order
    [[nodiscard]] std::string Fill(std::string_view pattern, std::initializer_list<std::string_view> values);
    // every key with the prefix, as a JSON object, for the tab page
    [[nodiscard]] std::string TextJson(Language language, std::string_view prefix);
    // false when a language file in the DLL isn't valid JSON
    [[nodiscard]] bool CatalogueLoaded() noexcept;

    // Fight dates are kept as "4E201-08-17" (year, month, day). Saves from 0.3.x hold the game's own text,
    // "17th of Last Seed, 4E 201", in whatever language the game was in; that is read when its month is one
    // of the catalogue's, and shown as it is otherwise.
    [[nodiscard]] std::string StoredDate(int year, int month, int day);
    [[nodiscard]] std::string LocalDate(std::string_view stored, Language language);
    // the snapshot's dates in the language, with the page's text added under "text"
    [[nodiscard]] std::string LocalizeSnapshot(std::string_view snapshot, Language language);
}
