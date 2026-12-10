#pragma once
#include "features/menu/core/Json.h"
#include <array>

namespace DovahMenu::Core::Locale
{
    inline constexpr std::array<const char*, 10> Codes{ "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" };
    bool Known(std::string_view a_code);
    std::string FromGame(std::string_view a_language);
    std::string Text(const Json& a_english, const Json& a_selected, std::string_view a_key);
}
