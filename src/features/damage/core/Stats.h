#pragma once

#include "Model.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dovah::core
{
    // One health-damage hit with its names already looked up.
    struct StatHit
    {
        std::uint32_t target{};    // reference FormIDs, 0 = none
        std::uint32_t attacker{};
        std::string targetName;
        std::string attackerName;
        std::string sourceName;    // weapon or spell, "" when the hit couldn't be matched
        std::uint32_t source{};    // its FormID, 0 when the hit couldn't be matched (DDA-46)
        float amount{};
        bool kill{ false };
        bool targetIsPlayer{ false };
        bool attackerIsPlayer{ false };
        bool targetIsFollower{ false };
        bool attackerIsFollower{ false };
        // the actors' races (FormIDs and names), for the per-race records; 0 and "" when unknown
        std::uint32_t targetRace{};
        std::string targetRaceName;
        std::uint32_t attackerRace{};
        std::string attackerRaceName;
        TimePoint when{};
    };

    struct ActorStats
    {
        std::uint32_t formId{};
        std::string name;
        double dealt{};
        double taken{};
        std::uint32_t hitsDealt{};
        std::uint32_t hitsTaken{};
        std::uint32_t kills{};
        bool killed{ false };
        std::string lastHitSource;
        std::string lastHitBy;
        TimePoint lastHit{};
        bool hasLastHit{ false };
        TimePoint lastSeen{};
    };

    // the player's side only
    struct StatTotals
    {
        double dealt{};
        double taken{};
        std::uint32_t hits{};
        std::uint32_t hitsTaken{};
        std::uint32_t kills{};
        float biggestHit{};
        std::string biggestHitTarget;
        std::string biggestHitSource;
    };

    // Counters since the last load. Not thread safe: only the game thread touches it.
    class Stats
    {
    public:
        static constexpr std::size_t kMaxActors = 256;

        Stats() { _actors.reserve(kMaxActors); }

        void Record(const StatHit& hit);
        [[nodiscard]] const ActorStats* Find(std::uint32_t formId) const noexcept;
        [[nodiscard]] const StatTotals& Totals() const noexcept { return _totals; }
        [[nodiscard]] std::size_t ActorCount() const noexcept { return _actors.size(); }
        // biggest dealt + taken first
        [[nodiscard]] std::string ActorsJson(std::size_t limit, TimePoint now) const;
        void Clear() noexcept;

    private:
        ActorStats& Touch(std::uint32_t formId, const std::string& name, TimePoint when);

        std::vector<ActorStats> _actors;
        StatTotals _totals;
    };

    [[nodiscard]] std::string JsonEscape(std::string_view text);
}
