#pragma once

#include <cstdint>

// Critical-hit labels (DDA-16). TESHitEvent has no critical flag, but the game keeps its own record of an
// actor's last hit (HitData, CommonLib's layout) with one. The record can be from an earlier hit, or from a
// layout this build gets wrong, so a hit is only labelled from it when the record names the same attacker,
// target and weapon, and isn't the record an earlier number already used. Anything else is no label.
namespace dovah::core
{
    // HitData's flags (CommonLib RE::HitData::Flag)
    inline constexpr std::uint32_t kHitCritical = 1U << 3;
    inline constexpr std::uint32_t kHitSneakAttack = 1U << 11;

    // what was read from the record, as plain values
    struct LastHitFacts
    {
        std::uint32_t aggressor{};  // handles
        std::uint32_t target{};
        std::uint32_t weapon{};     // FormID, 0 for none
        float damage{};
        float x{};
        float y{};
        float z{};
        std::uint32_t flags{};

        [[nodiscard]] bool SameRecord(const LastHitFacts& other) const noexcept
        {
            return aggressor == other.aggressor && target == other.target && weapon == other.weapon && damage == other.damage &&
                   x == other.x && y == other.y && z == other.z && flags == other.flags;
        }
    };

    enum class LastHitMatch : std::uint8_t
    {
        Matched,
        OtherHit,   // another attacker, target or weapon
        Stale,      // the record an earlier number already used
        NoWeapon,   // the hit wasn't a weapon's, so there's nothing to match
    };

    // the log's word for each
    [[nodiscard]] constexpr const char* LastHitMatchName(LastHitMatch match) noexcept
    {
        switch (match) {
        case LastHitMatch::Matched: return "matched";
        case LastHitMatch::OtherHit: return "another hit";
        case LastHitMatch::Stale: return "already used";
        default: return "not a weapon hit";
        }
    }

    // Every comparison is logged with its fields for the first this many weapon hits of a session, whatever
    // bDebugLogging says, so the first log shows whether this runtime's record has the layout read here.
    inline constexpr std::uint32_t kLastHitLogFirst = 50;

    [[nodiscard]] constexpr LastHitMatch MatchLastHit(const LastHitFacts& facts, std::uint32_t attacker, std::uint32_t target,
                                                      std::uint32_t weapon, const LastHitFacts* used) noexcept
    {
        if (weapon == 0) return LastHitMatch::NoWeapon;
        if (facts.aggressor != attacker || facts.target != target || facts.weapon != weapon) return LastHitMatch::OtherHit;
        if (used && used->SameRecord(facts)) return LastHitMatch::Stale;
        return LastHitMatch::Matched;
    }
}
