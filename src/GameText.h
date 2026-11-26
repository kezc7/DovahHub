#pragma once
// DHUB-195: the game's "$Key" text, for the Skills and Mods tabs (src/GameText.cpp).
#include <string>
#include <unordered_map>

namespace DovahHub::GameText
{
    // The loose Data\Interface\Translations files for the game's language, keyed lower-case, read once.
    const std::unordered_map<std::wstring, std::wstring>& LooseTranslations();
    // "$Key" -> the text the game shows; anything else as is.
    std::string TranslateUiText(const std::string& text);
}
