#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "RE/N/NiSmartPointer.h"

namespace RE
{
    class Actor;
    class NiNode;
    class TESObjectARMO;
    class TESRace;
}

namespace DovahHub
{
    RE::NiPointer<RE::NiNode> LoadCreaturePreview(RE::Actor* a_actor);

    // DHUB-51: a creature copy built from records alone, for actors that aren't loaded (or never placed): the
    // race's skeleton, the skin's models, then each armour's models for that race (a saddle). A skin model
    // that won't load fails the copy; an armour model that won't load is skipped. a_logId names it in the log.
    // a_sharedLinks (DHUB-77): how many skin instances or skin arrays the copy shares with the model database's
    // models it was cloned from. 0 means the copy is its own and may be freed (PreviewLifetime.h).
    RE::NiPointer<RE::NiNode> LoadCreatureFromRecords(RE::TESRace* a_race, bool a_female, RE::TESObjectARMO* a_skin,
                                                      const std::vector<RE::TESObjectARMO*>& a_armor, std::uint32_t a_logId,
                                                      int* a_sharedLinks = nullptr);

    // Swaps the diffuse texture of every shape in a copy whose name is match, or whose diffuse path starts with it
    // ({match, diffuse} pairs). Only on a copy whose shader properties are its own (LoadCopy checks that).
    // Returns how many shapes changed; an override that matched nothing is logged.
    int ApplyDiffuseOverrides(RE::NiNode* a_copy, const std::vector<std::pair<std::string, std::string>>& a_overrides, std::uint32_t a_logId);
}
