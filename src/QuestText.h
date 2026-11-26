#pragma once
// DHUB-195: the journal's categories and a quest's text with its tokens filled in (src/QuestText.cpp).
// Game thread.
#include <string>
#include <string_view>

namespace DovahHub::QuestText
{
    // A location's bucket from its LocType keywords ("Cities", "Dungeons", ... "Other").
    std::string LocationCategory(RE::BGSLocation* location);
    // The game's quest type as the journal groups it; "Other" without one.
    std::string QuestCategory(RE::QUEST_DATA::Type type);
    bool EqualsIgnoreCase(std::string_view a, std::string_view b);
    // "BanditChief" -> "Bandit Chief".
    std::string HumanizeAliasName(std::string_view name);
    // An <Alias=...> token: the alias's name, or its pronoun for a modifier.
    std::string ResolveAliasToken(RE::TESQuest* quest, std::string_view aliasName, std::string_view modifier);
    // The text with its <Alias=...> and <Global=...> tokens filled in.
    std::string ResolveQuestText(RE::TESQuest* quest, std::string_view text);
}
