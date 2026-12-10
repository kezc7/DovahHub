#pragma once

#include "Model.h"
#include "Stats.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dovah::core
{
    // where and when in the game a hit or a fight happened
    struct GameMoment
    {
        double days{};     // Calendar::GetDaysPassed
        std::string date;  // as the game writes it
        std::string place;
        TimePoint now{};
    };

    struct FoeTotal
    {
        std::uint32_t formId{};
        std::string name;
        double taken{};
        bool killed{ false };
    };

    struct Fight
    {
        double startDays{};
        std::string date;
        std::string place;
        float seconds{};
        // DDA-45: the seconds the game wasn't paused, from its start to its last blow; 0 in fights saved before 0.4.22
        float active{};
        double dealt{};
        double taken{};
        double followerDealt{};
        std::uint32_t hits{};
        std::uint32_t hitsTaken{};
        std::uint32_t kills{};
        float biggestHit{};
        std::string biggestHitTarget;
        std::string biggestHitSource;
        // most damage first, three once the fight is over
        std::vector<FoeTotal> foes;
    };

    struct DayTotals
    {
        std::int32_t day{};
        std::string date;
        double dealt{};
        double taken{};
        std::uint32_t hits{};
        std::uint32_t kills{};
        std::uint32_t fights{};
    };

    struct BestOf
    {
        double value{};
        std::string what;    // target, or the fight's place
        std::string source;  // weapon or spell for a hit
        std::string date;
    };

    struct Records
    {
        BestOf biggestHit;
        BestOf mostDamageFight;
        BestOf mostKillsFight;
        BestOf longestFight;  // seconds
        BestOf highestDps;    // DDA-45: the fight with the most damage a second
    };

    struct FollowerTotals
    {
        std::uint32_t formId{};
        std::string name;
        double dealt{};
        double taken{};
        std::uint32_t hits{};
        float biggestHit{};
        std::string biggestHitTarget;
        double lastSeenDays{};
    };

    // The player against one race (a creature kind or a people): the save's Bestiary.
    struct RaceTotals
    {
        std::uint32_t formId{};
        std::string name;
        std::uint32_t kills{};
        double dealt{};   // the player's damage to them
        double taken{};   // their damage to the player
        std::uint32_t hits{};
        float biggestHit{};
        std::string firstKillDate;
        double lastSeenDays{};
    };

    // DDA-46: the player's own damage with one weapon or spell, the Arsenal page's row
    struct ArmsTotals
    {
        std::uint32_t formId{};
        std::string name;
        double dealt{};
        std::uint32_t hits{};
        std::uint32_t kills{};
        float biggestHit{};
    };

    // DDA-45: a fight's damage a second: what the player dealt over its active seconds (its length for a fight saved
    // before they were counted), never over less than kMinDpsSeconds, so a one-blow fight doesn't read as hundreds
    inline constexpr float kMinDpsSeconds = 3.0F;
    [[nodiscard]] double FightDps(const Fight& fight) noexcept;

    struct Lifetime
    {
        double dealt{};
        double taken{};
        std::uint64_t hits{};
        std::uint64_t kills{};
    };

    // Fights, game days, records and follower totals for the save. Bounded, and
    // like Stats only the game thread touches it.
    class History
    {
    public:
        static constexpr std::size_t kMaxFights = 25;
        static constexpr std::size_t kMaxDays = 30;
        static constexpr std::size_t kMaxFollowers = 32;
        static constexpr std::size_t kMaxRaces = 128;
        static constexpr std::size_t kMaxArms = 32;
        static constexpr std::size_t kFightFoes = 3;
        static constexpr std::size_t kOpenFoes = 16;
        // out of combat and no hits for this long ends a fight
        static constexpr std::chrono::seconds kFightEnd{ 5 };

        void Record(const StatHit& hit, const GameMoment& at);
        // every frame; paused: the game is paused (a menu), so the frame's time isn't the fight's (DDA-45)
        void Update(bool playerInCombat, const GameMoment& at, bool paused = false);
        // a load or new game: an open fight is dropped, not saved half done
        void DropOpenFight() noexcept { _open.reset(); }

        [[nodiscard]] const std::optional<Fight>& OpenFight() const noexcept { return _open; }
        [[nodiscard]] const std::deque<Fight>& Fights() const noexcept { return _fights; }
        [[nodiscard]] const std::deque<DayTotals>& Days() const noexcept { return _days; }
        [[nodiscard]] const Records& Best() const noexcept { return _records; }
        [[nodiscard]] const std::vector<FollowerTotals>& Followers() const noexcept { return _followers; }
        [[nodiscard]] const Lifetime& Totals() const noexcept { return _lifetime; }
        [[nodiscard]] const std::vector<RaceTotals>& Races() const noexcept { return _races; }
        [[nodiscard]] const std::vector<ArmsTotals>& Arsenal() const noexcept { return _arsenal; }
        // DDA-45: the open fight's unpaused seconds so far, and when it began, for the live readout
        [[nodiscard]] float OpenActive() const noexcept { return _openActive; }
        [[nodiscard]] TimePoint OpenStart() const noexcept { return _openStart; }
        // how many fights have closed since the History was made; a change means a new Fights().front()
        [[nodiscard]] std::uint64_t ClosedFights() const noexcept { return _closed; }
        // the newest closed fight as JSON, as Encode writes it; "null" when there is none
        [[nodiscard]] std::string LatestFightJson() const;
        // the races with the most kills first, then the most damage; at most limit of them
        [[nodiscard]] std::string RacesJson(std::size_t limit) const;

        // closed fights and everything else, not the open fight
        [[nodiscard]] std::string Encode() const;
        [[nodiscard]] bool Decode(std::string_view data);
        // follower FormIDs after a load order change; return 0 to drop one
        template <class Resolve>
        void ResolveFollowers(Resolve&& resolve)
        {
            std::erase_if(_followers, [&](FollowerTotals& follower) { return (follower.formId = resolve(follower.formId)) == 0; });
        }
        // race FormIDs after a load order change; return 0 to drop one
        template <class Resolve>
        void ResolveRaces(Resolve&& resolve)
        {
            std::erase_if(_races, [&](RaceTotals& race) { return (race.formId = resolve(race.formId)) == 0; });
        }
        // weapon and spell FormIDs after a load order change; return 0 to drop one (DDA-46)
        template <class Resolve>
        void ResolveArsenal(Resolve&& resolve)
        {
            std::erase_if(_arsenal, [&](ArmsTotals& arms) { return (arms.formId = resolve(arms.formId)) == 0; });
        }
        // the DovahHub tab's snapshot, with the session's totals from Stats
        [[nodiscard]] std::string SnapshotJson(const StatTotals& session, TimePoint now) const;
        void Clear() noexcept;

    private:
        void Close();
        DayTotals& Day(const GameMoment& at);
        FollowerTotals& Follower(std::uint32_t formId, const std::string& name, const GameMoment& at);
        RaceTotals& Race(std::uint32_t formId, const std::string& name, const GameMoment& at);
        ArmsTotals& Arms(std::uint32_t formId, const std::string& name);

        std::optional<Fight> _open;
        TimePoint _openStart{};
        TimePoint _lastActive{};
        // DDA-45: the open fight's unpaused seconds so far, and as they were at its last blow
        float _openActive{};
        float _activeAtLast{};
        TimePoint _lastUpdate{};
        std::deque<Fight> _fights;
        std::deque<DayTotals> _days;
        Records _records;
        std::vector<FollowerTotals> _followers;
        std::vector<RaceTotals> _races;
        std::vector<ArmsTotals> _arsenal;
        Lifetime _lifetime;
        std::uint64_t _closed{};
    };
}
