#include "pch.h"
#include "PeopleFacts.h"

// DHUB-195: moved from main.cpp's hub/People.inc as it was, into a translation unit of its own. What the game knows
// about a person: retired by a quest, talked to the player, their relationship rank's name, a faction rank's title and
// the hold they live in. No state.
namespace DovahHub::PeopleFacts
{
    // There's no met flag on Actor or TESNPC here, so the condition is evaluated directly, the same check dialogue uses.
    // Unloaded NPCs are only reachable through the global form map (ProcessLists only covers loaded actors).

    // A quest can retire an earlier story-stage reference with Disable().
    // Not being loaded is different; deceased people remain part of the list.
    bool IsRetiredLivingPerson(const RE::Actor* actor)
    {
        return actor->IsDisabled() && !actor->IsDead();
    }

    bool HasTalkedToPlayer(RE::Actor* actor, RE::PlayerCharacter* player)
    {
        RE::TESConditionItem condition;
        condition.data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetTalkedToPC;
        condition.data.comparisonValue.f = 1.0f;
        condition.data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
        condition.data.object = RE::CONDITIONITEMOBJECT::kSelf;
        RE::ConditionCheckParams params(actor, player);
        return condition.IsTrue(params);
    }

    const char* RelationshipName(RE::BGSRelationship::RELATIONSHIP_LEVEL level)
    {
        using Level = RE::BGSRelationship::RELATIONSHIP_LEVEL;
        switch (level) {
        case Level::kLover:
            return "Lover";
        case Level::kAlly:
            return "Ally";
        case Level::kConfidant:
            return "Confidant";
        case Level::kFriend:
            return "Friend";
        case Level::kAcquaintance:
            return "Acquaintance";
        case Level::kRival:
            return "Rival";
        case Level::kFoe:
            return "Foe";
        case Level::kEnemy:
            return "Enemy";
        case Level::kArchnemesis:
            return "Archnemesis";
        }
        return "Acquaintance";
    }

    // Rank titles are assumed to be in rank order (rank 0 first); CommonLib has no lookup for this.
    std::string FactionRankTitle(RE::TESFaction* faction, std::int32_t rank, bool female)
    {
        std::int32_t index = 0;
        for (const auto* data : faction->rankData) {
            if (index++ != rank || !data) {
                continue;
            }
            const auto& title = female && !data->femaleRankTitle.empty() ? data->femaleRankTitle : data->maleRankTitle;
            return title.empty() ? std::string() : std::string(title.c_str());
        }
        return {};
    }

    // Walk up the location hierarchy to the enclosing hold (holds carry LocTypeHold).
    std::string HoldOf(RE::BGSLocation* location)
    {
        for (auto* current = location; current; current = current->parentLoc) {
            if (current->HasKeywordByEditorID("LocTypeHold")) {
                const char* name = current->GetName();
                return name ? name : "";
            }
        }
        return {};
    }

    // The player's name, or "Unknown" (moved here from hub/Common.inc).
    std::string ResolvePlayerName()
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return "Unknown";
        }

        const auto* name = player->GetName();
        if (!name || *name == '\0') {
            return "Unknown";
        }

        return name;
    }

    // The name of the location the player is in, or "" (moved here from hub/Bestiary.inc).
    std::string PlayerLocationName()
    {
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* location = player->GetCurrentLocation()) {
                if (const char* name = location->GetName(); name && name[0] != '\0') {
                    return name;
                }
            }
        }
        return {};
    }
}
