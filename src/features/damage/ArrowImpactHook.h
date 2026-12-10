#pragma once

#include <RE/Skyrim.h>

namespace dovah
{
    // Read-only hook on ArrowProjectile::AddImpact. Records where the player's
    // arrows land, and logs every impact when bArrowImpactProbe is on.
    // See docs/evidence/arrow-impact-hook.md.
    struct ArrowImpactHook
    {
        // CommonLib says void, but on AE it returns the new ImpactData and the
        // caller uses it. Dropping it crashes.
        using Function = RE::Projectile::ImpactData* (*)(RE::ArrowProjectile*, RE::TESObjectREFR*, const RE::NiPoint3&,
                                                         const RE::NiPoint3&, RE::hkpCollidable*, std::int32_t, std::uint32_t);

        static void Install(bool recordLocations, bool probeLogging) noexcept;
        static RE::Projectile::ImpactData* Thunk(RE::ArrowProjectile* projectile, RE::TESObjectREFR* ref,
                                                 const RE::NiPoint3& targetLoc, const RE::NiPoint3& velocity,
                                                 RE::hkpCollidable* collidable, std::int32_t arg6, std::uint32_t arg7) noexcept;
        static inline Function Original{};
        static inline bool Installed{ false };
        static inline bool RecordLocations{ false };
        static inline bool ProbeLogging{ false };
    };
}
