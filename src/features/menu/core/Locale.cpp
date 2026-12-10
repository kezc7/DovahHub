#include "features/menu/core/Locale.h"
#include "features/menu/core/Catalog.h"
#include <algorithm>

namespace DovahMenu::Core::Locale
{
    bool Known(std::string_view a_code) { return std::any_of(Codes.begin(), Codes.end(), [a_code](auto code) { return a_code == code; }); }
    std::string FromGame(std::string_view a_language)
    {
        const auto value = ToLower(a_language);
        constexpr const char* names[]{"english", "french", "german", "italian", "spanish", "polish", "turkish", "schinese", "japanese", "korean"};
        for (std::size_t i = 0; i < Codes.size(); ++i) {
            if (value == names[i] || value == ToLower(Codes[i])) { return Codes[i]; }
        }
        if (value == "chinese" || value == "simplifiedchinese" || value == "zh-cn") { return "zh-CN"; }
        return "en";
    }
    std::string Text(const Json& a_english, const Json& a_selected, std::string_view a_key)
    {
        const auto selected = a_selected.text(a_key);
        return selected.empty() ? a_english.text(a_key, a_key) : selected;
    }
}
