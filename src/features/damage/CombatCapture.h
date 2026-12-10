#pragma once

#include "core/Aggregator.h"
#include "core/Elements.h"
#include "core/Config.h"
#include "core/HitMarker.h"
#include "core/LastHit.h"
#include "core/Location.h"
#include "core/StreamDetector.h"
#include "core/TickAccumulator.h"

#include <RE/Skyrim.h>

#include <atomic>

namespace dovah
{
    struct Diagnostics
    {
        std::uint64_t eventsCaptured{};
        std::uint64_t eventsDisplayed{};
        std::uint64_t eventsAggregated{};
        std::uint64_t eventsDropped{};
        std::uint64_t peakQueueDepth{};
    };

    // the game's own last-hit records read for crit labels, since the load (the self-test reads them)
    struct LastHitStats
    {
        std::uint32_t weaponHits{};  // weapon hits a record was looked for
        std::uint32_t read{};        // a record could be read
        std::uint32_t matched{};     // it named this hit
        std::uint32_t critical{};    // and said critical
    };

    // what the hit path learnt before the engine applied the damage
    struct DamageInfo
    {
        bool streaming{ false };
        RE::FormID source{};
    };

    // a hit waiting for the stats, ids only so it's safe to queue from a worker
    struct StatRecord
    {
        RE::FormID target{};
        RE::FormID attacker{};
        RE::FormID source{};
        float amount{};
        bool kill{ false };
        bool targetIsPlayer{ false };
        bool attackerIsPlayer{ false };
        bool targetIsFollower{ false };
        bool attackerIsFollower{ false };
        core::TimePoint when{};
    };

    class CombatCapture
    {
    public:
        static CombatCapture& GetSingleton() noexcept;

        void Initialise(const core::Config& config);
        // a setting changed in game, the queues are kept
        void ApplyConfig(const core::Config& config) noexcept;
        void Reset() noexcept;
        void OnHit(const RE::TESHitEvent& event) noexcept;
        DamageInfo OnHealthDamage(RE::Actor* target, RE::Actor* attacker, float amount) noexcept;
        // called after the original, so health already includes the hit
        void AfterHealthDamage(RE::Actor* target, RE::Actor* attacker, float amount, bool targetWasDead,
                               const DamageInfo& info) noexcept;
        // game thread, drains what the hit path queued for the stats
        std::size_t TakeStats(StatRecord* output, std::size_t capacity) noexcept;
        // game thread: a healing number worked out from health samples, into the same queue as the hits
        [[nodiscard]] bool QueueHealing(const core::PresentationEvent& event) noexcept;
        // the actors the player hit in the last `window`, newest first (healing watches them)
        std::size_t RecentTargets(RE::RefHandle* output, std::size_t capacity, core::TimePoint now, core::Duration window) const noexcept;
        [[nodiscard]] LastHitStats GetLastHitStats() const noexcept;
        [[nodiscard]] core::HitMarkerFrame HitMarkerAt(core::TimePoint now) const noexcept;
        void OnArrowImpact(std::uint32_t targetFormID, std::uint32_t shooterFormID, core::BodyPart part) noexcept;

        // damage arrives on worker threads, these all lock
        std::size_t Flush(core::TimePoint now, core::AggregationResult* output, std::size_t capacity) noexcept;
        void ClearQueue() noexcept;
        void RecordDropped() noexcept;
        // a copy, since a setting can change while a frame or a hit is using it
        [[nodiscard]] core::Config GetConfig() const noexcept;

    private:
        struct PendingHit
        {
            RE::ActorHandle target;
            RE::ActorHandle aggressor;
            RE::FormID source{};
            RE::FormID projectile{};
            RE::stl::enumeration<RE::TESHitEvent::Flag, std::uint8_t> flags{ RE::TESHitEvent::Flag::kNone };
            core::TimePoint timestamp{};
            bool valid{ false };
        };

        CombatCapture() = default;
        // the newest hit event on target from attacker (a handle, 0 for none) within the attribution window
        [[nodiscard]] PendingHit* FindPending(RE::ActorHandle target, std::uint32_t attacker, core::TimePoint now) noexcept;
        [[nodiscard]] bool ShouldShow(RE::Actor* target, RE::Actor* aggressor) const noexcept;

        mutable std::mutex _lock;
        core::Config _config{};
        // read before the lock is taken
        std::atomic<bool> _logHealthDamage{ false };
        core::Aggregator _aggregator{ 256 };
        core::TickAccumulator _ticks{};
        core::ImpactTable _impacts{};
        core::StreamDetector _streams{};
        core::HitMarker _hitMarker{};
        std::array<PendingHit, 256> _pending{};
        // the last-hit record each target's latest number used, so an old record isn't read twice
        std::array<std::pair<RE::RefHandle, core::LastHitFacts>, 32> _usedHits{};
        std::size_t _nextUsed{};
        std::array<std::pair<RE::RefHandle, core::TimePoint>, 16> _recentTargets{};
        core::DamageOverTime _damageOverTime{};
        std::size_t _nextRecent{};
        LastHitStats _lastHits{};
        std::array<StatRecord, 512> _stats{};
        std::size_t _statsHead{};
        std::size_t _statsCount{};
        std::size_t _nextPending{};
        Diagnostics _diagnostics{};
        std::uint32_t _generation{};
    };

    struct HitEventSink final : RE::BSTEventSink<RE::TESHitEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* event,
                                              RE::BSTEventSource<RE::TESHitEvent>*) override;
    };

    struct ActorDamageHook
    {
        using ActorFunction = void (*)(RE::Actor*, RE::Actor*, float);
        using CharacterFunction = void (*)(RE::Character*, RE::Actor*, float);
        using PlayerFunction = void (*)(RE::PlayerCharacter*, RE::Actor*, float);

        static void Install() noexcept;
        static void ActorThunk(RE::Actor* target, RE::Actor* attacker, float amount) noexcept;
        static void CharacterThunk(RE::Character* target, RE::Actor* attacker, float amount) noexcept;
        static void PlayerThunk(RE::PlayerCharacter* target, RE::Actor* attacker, float amount) noexcept;
        static inline ActorFunction ActorOriginal{};
        static inline CharacterFunction CharacterOriginal{};
        static inline PlayerFunction PlayerOriginal{};
        static inline bool Installed{ false };
    };
}
