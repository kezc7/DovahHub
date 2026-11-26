#include "pch.h"
#include "QuestText.h"

#include <cmath>
#include <cstdio>

// DHUB-195: moved from main.cpp's hub/Magic.inc as it was, into a translation unit of its own.
// The journal's location and quest categories, and a quest's text with its <Alias=...> and <Global=...> tokens
// filled in as the game does.
namespace DovahHub::QuestText
{
    // Best-effort mapping from vanilla LocType keywords to location buckets.
    std::string LocationCategory(RE::BGSLocation* location)
    {
        if (location->HasKeywordByEditorID("LocTypeCity")) {
            return "Cities";
        }
        if (location->HasKeywordByEditorID("LocTypeTown")) {
            return "Towns";
        }
        if (location->HasKeywordByEditorID("LocTypeSettlement")) {
            return "Settlements";
        }
        if (location->HasAnyKeywordByEditorID(
                { "LocTypeCamp", "LocTypeGiantCamp", "LocTypeOrcStronghold", "LocTypeBanditCamp" })) {
            return "Camps";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeMilitaryFort", "LocTypeFort", "LocTypeCastle" })) {
            return "Fortresses";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeDungeon", "LocTypeCave", "LocTypeDraugrCrypt",
                "LocTypeMine", "LocTypeShipwreck", "LocTypeWarZone", "LocTypeCombatHideout",
                "LocTypeClearable" })) {
            return "Dungeons";
        }
        return "Other";
    }

    // The game's quest type, one category each, grouped as the vanilla journal does.
    // Quests without a type go under "Other".
    std::string QuestCategory(RE::QUEST_DATA::Type type)
    {
        using Type = RE::QUEST_DATA::Type;
        switch (type) {
        case Type::kMainQuest: return "Main Quest";
        case Type::kMagesGuild: return "College of Winterhold";
        case Type::kThievesGuild: return "Thieves Guild";
        case Type::kDarkBrotherhood: return "Dark Brotherhood";
        case Type::kCompanionsQuest: return "Companions";
        case Type::kMiscellaneous: return "Miscellaneous";
        case Type::kDaedric: return "Daedric";
        case Type::kSideQuest: return "Side Quest";
        case Type::kCivilWar: return "Civil War";
        case Type::kDLC01_Vampire: return "Dawnguard";
        case Type::kDLC02_Dragonborn: return "Dragonborn";
        default: return "Other";
        }
    }

    // Quest text carries substitution tokens ("<Alias=Target>", "<Alias.ShortName=Target>",
    // "<Global=Count>" ...) that the game fills in at display time. Resolve reference aliases
    // through the quest's alias map and globals by editor ID. Anything else (location aliases,
    // empty aliases) falls back to the alias name, spaced out, so a raw token never shows.
    bool EqualsIgnoreCase(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    }

    // "BanditLeader" -> "Bandit Leader", "Mine_Boss" -> "Mine Boss".
    std::string HumanizeAliasName(std::string_view name)
    {
        std::string out;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char c = name[i];
            if (c == '_') {
                out.push_back(' ');
                continue;
            }
            if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && std::islower(static_cast<unsigned char>(name[i - 1]))) {
                out.push_back(' ');
            }
            out.push_back(c);
        }
        return out;
    }

    std::string ResolveAliasToken(RE::TESQuest* quest, std::string_view aliasName, std::string_view modifier)
    {
        RE::TESObjectREFR* ref = nullptr;
        if (quest) {
            for (auto* alias : quest->aliases) {
                if (!alias || !EqualsIgnoreCase(alias->aliasName.c_str(), aliasName)) {
                    continue;
                }
                if (std::string_view(alias->GetTypeString().c_str()) == std::string_view("Ref")) {
                    ref = static_cast<RE::BGSRefAlias*>(alias)->GetReference();
                }
                break;
            }
        }

        const bool pronoun = modifier.starts_with("Pronoun");
        if (ref) {
            auto* actor = ref->As<RE::Actor>();
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (pronoun && npc) {
                const bool female = npc->IsFemale();
                std::string word = "they";
                if (modifier.find("PosObj") != std::string_view::npos) {
                    word = female ? "hers" : "his";
                } else if (modifier.find("Pos") != std::string_view::npos) {
                    word = female ? "her" : "his";
                } else if (modifier.find("Obj") != std::string_view::npos) {
                    word = female ? "her" : "him";
                } else if (modifier.find("Ref") != std::string_view::npos) {
                    word = female ? "herself" : "himself";
                } else {
                    word = female ? "she" : "he";
                }
                if (modifier.find("Cap") != std::string_view::npos && !word.empty()) {
                    word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
                }
                return word;
            }
            if (modifier == std::string_view("ShortName") && npc && !npc->shortName.empty()) {
                return npc->shortName.c_str();
            }
            if (const char* name = ref->GetDisplayFullName(); name && name[0] != '\0') {
                return name;
            }
        }
        if (pronoun) {
            if (modifier.find("PosObj") != std::string_view::npos) return "theirs";
            if (modifier.find("Pos") != std::string_view::npos) return "their";
            if (modifier.find("Obj") != std::string_view::npos) return "them";
            if (modifier.find("Ref") != std::string_view::npos) return "themselves";
            return "they";
        }
        return HumanizeAliasName(aliasName);
    }

    std::string ResolveQuestText(RE::TESQuest* quest, std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const auto open = text.find('<', pos);
            const auto close = open == std::string_view::npos ? std::string_view::npos : text.find('>', open);
            if (open == std::string_view::npos || close == std::string_view::npos) {
                out.append(text.substr(pos));
                break;
            }
            out.append(text.substr(pos, open - pos));
            const auto token = text.substr(open + 1, close - open - 1);
            const auto equals = token.find('=');
            const auto kind = equals == std::string_view::npos ? std::string_view{} : token.substr(0, equals);
            const auto name = equals == std::string_view::npos ? std::string_view{} : token.substr(equals + 1);

            if (kind == std::string_view("Global") && !name.empty()) {
                auto* global = RE::TESForm::LookupByEditorID<RE::TESGlobal>(name);
                if (global && std::isfinite(global->value)) {
                    char buffer[32]{};
                    if (global->value == std::floor(global->value)) {
                        std::snprintf(buffer, sizeof(buffer), "%.0f", global->value);
                    } else {
                        std::snprintf(buffer, sizeof(buffer), "%.1f", global->value);
                    }
                    out += buffer;
                } else {
                    out += '?';
                }
            } else if (kind.starts_with("Alias") && !name.empty() && (kind.size() == 5 || kind[5] == '.')) {
                out += ResolveAliasToken(quest, name, kind.size() > 5 ? kind.substr(6) : std::string_view{});
            } else {
                // Not a substitution token (e.g. literal angle brackets): keep it.
                out.append(text.substr(open, close - open + 1));
            }
            pos = close + 1;
        }
        return out;
    }
}
