#include "pch.h"
#include "Plugin.h"

#include "Ground.h"

#include "GameThread.h"

namespace dovah::Ground
{
    bool CanCast(RE::TESObjectCELL* a_cell) { return a_cell && a_cell->GetbhkWorld() && RE::bhkCollisionFilter::GetSingleton(); }

    // as StandingBanners' GroundBelow (DHR-79): a hit on someone, or on a_skip, is passed through and the ray cast again
    // from just beyond it, a few times at most
    std::optional<float> FirstHit(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, const RE::TESObjectREFR* a_skip)
    {
        GameThread::Note("placing on the ground");
        auto* world = a_cell ? a_cell->GetbhkWorld() : nullptr;
        auto* filter = RE::bhkCollisionFilter::GetSingleton();
        const auto line = a_to - a_from;
        const float length = line.Length();
        if (!world || !filter || length <= 0.0f) return std::nullopt;
        const float scale = RE::bhkWorld::GetWorldScale();
        float       start = 0.0f;  // the fraction of the way this cast starts at
        for (int attempt = 0; attempt < 4 && start < 1.0f; ++attempt) {
            RE::bhkPickData pick;
            pick.rayInput.from = RE::hkVector4((a_from + line * start) * scale);
            pick.rayInput.to = RE::hkVector4(a_to * scale);
            // DHUB-215: CommonLibSSE-NG 8b032fa wraps the same 32 bits in a CFilter
            pick.rayInput.filterInfo.filter = (filter->GetNewSystemGroup() << 16) | static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);
            float at;
            bool  skip;
            {
                RE::BSReadLockGuard lock(world->worldLock);
                world->PickObject(pick);
                if (!pick.rayOutput.HasHit()) return std::nullopt;
                at = start + (1.0f - start) * pick.rayOutput.hitFraction;
                const auto* hit = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable);
                skip = hit && (hit == a_skip || hit->Is(RE::FormType::ActorCharacter));
            }
            if (!skip) return at;
            start = at + 1.0f / length;  // a unit beyond it
        }
        return std::nullopt;
    }

    std::optional<float> Below(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_at, float a_up, float a_down, const RE::TESObjectREFR* a_skip)
    {
        const RE::NiPoint3 from{ a_at.x, a_at.y, a_at.z + a_up };
        const RE::NiPoint3 to{ a_at.x, a_at.y, a_at.z - a_down };
        const auto         hit = FirstHit(a_cell, from, to, a_skip);
        if (!hit) return std::nullopt;
        return from.z + (to.z - from.z) * *hit;
    }
}
