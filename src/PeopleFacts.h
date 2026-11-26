#pragma once
// DHUB-195: what the game knows about a person (src/PeopleFacts.cpp). Game thread: each reads game forms.
#include <cstdint>
#include <string>

namespace DovahHub::PeopleFacts
{
    // A quest can retire an earlier story-stage reference with Disable(); deceased people remain part of the list.
    bool IsRetiredLivingPerson(const RE::Actor* actor);
    // The GetTalkedToPC dialogue condition, the same check dialogue uses.
    bool HasTalkedToPlayer(RE::Actor* actor, RE::PlayerCharacter* player);
    const char* RelationshipName(RE::BGSRelationship::RELATIONSHIP_LEVEL level);
    // Rank titles are assumed to be in rank order (rank 0 first).
    std::string FactionRankTitle(RE::TESFaction* faction, std::int32_t rank, bool female);
    // The enclosing hold (holds carry LocTypeHold), or "".
    std::string HoldOf(RE::BGSLocation* location);
    // The player's name, or "Unknown".
    std::string ResolvePlayerName();
    // The name of the location the player is in, or "".
    std::string PlayerLocationName();
}
