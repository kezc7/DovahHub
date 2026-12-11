#include "pch.h"
#include "Api.h"

#include "CombatCapture.h"
#include "FightLog.h"
#include "GameThread.h"
#include "core/ExceptionGuard.h"
#include "core/Stats.h"

// the host doesn't need the loader half, and it would pull in windows.h
#define DOVAHDAMAGE_API_NO_LOADER
#include "api/DovahDamage_API.h"

#include <atomic>
#include <cstddef>
#include <cstring>

#define DOVAH_STRINGIFY2(x) #x
#define DOVAH_STRINGIFY(x) DOVAH_STRINGIFY2(x)

namespace dovah::api
{
    namespace
    {
        using namespace DOVAHDAMAGE_API;

        // the game thread writes it; a DovahHub request reads the totals, so both take the lock
        std::mutex g_statsLock;
        core::Stats g_stats;
        // GetActorsJson hands out a pointer into this
        std::string g_json;
        // and GetSaveJson and GetRacesJson into these
        std::string g_saveJson;
        std::string g_racesJson;
        struct Listener
        {
            FightEndedFn fn{};
            void* context{};
        };
        std::array<Listener, 16> g_listeners{};

        // DHUB-220: the API answers from kPostLoad while Damage is on (g_serving, decided by DovahHub's FeatureHost), but
        // the counters and the fight record are filled only once the feature has started at kDataLoaded (g_started).
        std::atomic<bool> g_serving{ false };
        std::atomic<bool> g_started{ false };

        [[nodiscard]] bool OnGameThread() noexcept
        {
            return game_thread::OnIt();
        }

        // A data call does its work on the game thread once Damage has started. Before that (a mod asking at
        // kPostPostLoad) it answers as off the game thread: NotReady, "[]" or "", with nothing touched.
        [[nodiscard]] bool Ready() noexcept
        {
            return g_started.load(std::memory_order_acquire) && OnGameThread();
        }

        [[nodiscard]] std::string ActorName(RE::FormID id)
        {
            if (!id) return {};
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) return {};
            const char* name = actor->GetDisplayFullName();
            return name ? name : "";
        }

        // the actor's race FormID and name, for the per-race records
        void RaceOf(RE::FormID id, std::uint32_t& race, std::string& name)
        {
            if (!id) return;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            auto* kind = actor ? actor->GetRace() : nullptr;
            if (!kind) return;
            race = kind->GetFormID();
            const char* text = kind->GetName();
            name = text ? text : "";
        }

        [[nodiscard]] std::string FormName(RE::FormID id)
        {
            if (!id) return {};
            auto* form = RE::TESForm::LookupByID(id);
            if (!form) return {};
            const char* name = form->GetName();
            return name ? name : "";
        }

        Result GetTotals(Totals* out)
        {
            if (!Ready()) return Result::NotReady;
            if (!out || out->size < offsetof(Totals, dealt)) return Result::InvalidArgument;
            std::scoped_lock lock(g_statsLock);
            const auto& totals = g_stats.Totals();
            Totals filled{};
            filled.size = out->size;
            filled.dealt = totals.dealt;
            filled.taken = totals.taken;
            filled.hits = totals.hits;
            filled.hitsTaken = totals.hitsTaken;
            filled.kills = totals.kills;
            filled.biggestHit = totals.biggestHit;
            filled.biggestHitTarget = totals.biggestHitTarget.c_str();
            filled.biggestHitSource = totals.biggestHitSource.c_str();
            std::memcpy(out, &filled, std::min<std::size_t>(out->size, sizeof(Totals)));
            return Result::Ok;
        }

        Result GetActor(std::uint32_t refFormId, ActorStats* out)
        {
            if (!Ready()) return Result::NotReady;
            if (!out || out->size < offsetof(ActorStats, dealt)) return Result::InvalidArgument;
            std::scoped_lock lock(g_statsLock);
            const auto* actor = g_stats.Find(refFormId);
            if (!actor) return Result::InvalidId;
            ActorStats filled{};
            filled.size = out->size;
            filled.dealt = actor->dealt;
            filled.taken = actor->taken;
            filled.hitsDealt = actor->hitsDealt;
            filled.hitsTaken = actor->hitsTaken;
            filled.kills = actor->kills;
            filled.killed = actor->killed;
            filled.name = actor->name.c_str();
            filled.lastHitSource = actor->lastHitSource.c_str();
            filled.lastHitBy = actor->lastHitBy.c_str();
            filled.secondsSinceLastHit =
                actor->hasLastHit ? std::chrono::duration<float>(core::Clock::now() - actor->lastHit).count() : -1.0F;
            std::memcpy(out, &filled, std::min<std::size_t>(out->size, sizeof(ActorStats)));
            return Result::Ok;
        }

        const char* GetActorsJson(std::uint32_t limit)
        {
            if (!Ready()) return "[]";
            std::scoped_lock lock(g_statsLock);
            g_json = g_stats.ActorsJson(limit, core::Clock::now());
            return g_json.c_str();
        }

        Result ResetAll()
        {
            if (!Ready()) return Result::NotReady;
            std::scoped_lock lock(g_statsLock);
            g_stats.Clear();
            return Result::Ok;
        }

        Result GetSaveTotals(SaveTotals* out)
        {
            if (!Ready()) return Result::NotReady;
            if (!out || out->size < offsetof(SaveTotals, dealt)) return Result::InvalidArgument;
            const auto totals = fights::Totals();
            SaveTotals filled{};
            filled.size = out->size;
            filled.dealt = totals.dealt;
            filled.taken = totals.taken;
            filled.hits = totals.hits;
            filled.kills = totals.kills;
            filled.fights = totals.fights;
            filled.races = totals.races;
            std::memcpy(out, &filled, std::min<std::size_t>(out->size, sizeof(SaveTotals)));
            return Result::Ok;
        }

        const char* GetSaveJson()
        {
            if (!Ready()) return "";
            g_saveJson = fights::SaveJson();
            return g_saveJson.c_str();
        }

        const char* GetRacesJson(std::uint32_t limit)
        {
            if (!Ready()) return "[]";
            g_racesJson = fights::RacesJson(limit);
            return g_racesJson.c_str();
        }

        // DHUB-220: a listener added before Damage starts is kept, and hears the first fight that ends after it starts.
        Result AddFightListener(FightEndedFn fn, void* context)
        {
            if (!OnGameThread()) return Result::NotReady;
            if (!fn) return Result::InvalidArgument;
            for (const auto& listener : g_listeners) {
                if (listener.fn == fn && listener.context == context) return Result::Duplicate;
            }
            for (auto& listener : g_listeners) {
                if (!listener.fn) {
                    listener = { fn, context };
                    return Result::Ok;
                }
            }
            return Result::InvalidArgument;
        }

        Result RemoveFightListener(FightEndedFn fn, void* context)
        {
            if (!OnGameThread()) return Result::NotReady;
            for (auto& listener : g_listeners) {
                if (listener.fn == fn && listener.context == context && fn) {
                    listener = {};
                    return Result::Ok;
                }
            }
            return Result::InvalidId;
        }

        constexpr DovahDamageApi1 kApi1{
            kApiVersion1,
            DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MAJOR) "." DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MINOR) "." DOVAH_STRINGIFY(
                DOVAH_DAMAGE_VERSION_PATCH),
            DOVAH_DAMAGE_VERSION_MAJOR * 10000 + DOVAH_DAMAGE_VERSION_MINOR * 100 + DOVAH_DAMAGE_VERSION_PATCH,
            &GetTotals,
            &GetActor,
            &GetActorsJson,
            &ResetAll,
        };

        constexpr DovahDamageApi2 kApi2{
            kApiVersion2,
            DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MAJOR) "." DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MINOR) "." DOVAH_STRINGIFY(
                DOVAH_DAMAGE_VERSION_PATCH),
            DOVAH_DAMAGE_VERSION_MAJOR * 10000 + DOVAH_DAMAGE_VERSION_MINOR * 100 + DOVAH_DAMAGE_VERSION_PATCH,
            &GetTotals,
            &GetActor,
            &GetActorsJson,
            &ResetAll,
            &GetSaveTotals,
            &GetSaveJson,
            &GetRacesJson,
            &AddFightListener,
            &RemoveFightListener,
        };
    }

    namespace
    {
        void TickStats()
        {
            fights::BeginFrame();
            std::array<StatRecord, 128> records{};
            const auto count = CombatCapture::GetSingleton().TakeStats(records.data(), records.size());
            for (std::size_t i = 0; i < count; ++i) {
                const auto& record = records[i];
                core::StatHit hit;
                hit.target = record.target;
                hit.attacker = record.attacker;
                hit.targetName = ActorName(record.target);
                hit.attackerName = ActorName(record.attacker);
                hit.sourceName = FormName(record.source);
                hit.source = record.source;
                hit.amount = record.amount;
                hit.kill = record.kill;
                hit.targetIsPlayer = record.targetIsPlayer;
                hit.attackerIsPlayer = record.attackerIsPlayer;
                hit.targetIsFollower = record.targetIsFollower;
                hit.attackerIsFollower = record.attackerIsFollower;
                RaceOf(record.target, hit.targetRace, hit.targetRaceName);
                RaceOf(record.attacker, hit.attackerRace, hit.attackerRaceName);
                hit.when = record.when;
                {
                    std::scoped_lock lock(g_statsLock);
                    g_stats.Record(hit);
                }
                fights::Record(hit);
                if (hit.kill && hit.attackerIsPlayer && CombatCapture::GetSingleton().GetConfig().debugLogging) {
                    const auto totals = SessionTotals();
                    SKSE::log::info("DovahDamage: stats kill \"{}\" with \"{}\", totals dealt={:.0f} taken={:.0f} hits={} kills={}",
                                    hit.targetName, hit.sourceName, totals.dealt, totals.taken, totals.hits, totals.kills);
                }
            }
            // a listener may remove itself, so they're called from a copy
            if (const auto ended = fights::Update()) {
                const auto listeners = g_listeners;
                for (const auto& listener : listeners) {
                    if (!listener.fn) continue;
                    // another mod's code: one that throws doesn't keep the rest from hearing (DDA-29)
                    (void) core::RunGuarded([&] { listener.fn(ended->c_str(), listener.context); }, [](const std::exception*) {
                        SKSE::log::error("DovahDamage: a fight listener threw; the others are still told");
                    });
                }
            }
        }
    }

    void Tick() noexcept
    {
        // DDA-29: noexcept, so a throw from here would end the game; whatever goes wrong, it's logged once and the
        // frame goes on
        static bool toldThrow = false;
        (void) core::RunGuarded(TickStats, [](const std::exception*) {
            if (!toldThrow) {
                toldThrow = true;
                SKSE::log::error("DovahDamage: the frame's stats work threw; it goes on next frame (logged once)");
            }
        });
    }

    core::StatTotals SessionTotals()
    {
        std::scoped_lock lock(g_statsLock);
        return g_stats.Totals();
    }

    void Reset() noexcept
    {
        std::scoped_lock lock(g_statsLock);
        g_stats.Clear();
    }

    void SetServing(bool serving) noexcept
    {
        g_serving.store(serving, std::memory_order_release);
    }

    void SetStarted() noexcept
    {
        g_started.store(true, std::memory_order_release);
    }

    const void* Request(std::uint32_t version) noexcept
    {
        // DHUB-213: off (the switch, or the old DovahDamage.dll still loaded) answers as "not installed" did. DHUB-220:
        // decided at kPostLoad, so a mod asking at kPostPostLoad gets the table while Damage is on.
        if (!g_serving.load(std::memory_order_acquire)) return nullptr;
        if (version == kApiVersion1) return &kApi1;
        if (version == kApiVersion2) return &kApi2;
        return nullptr;
    }
}

// DHUB-213: exported from DovahHub.dll under DovahDamage's name, so a mod's DovahDamage_API.h that looks in
// DovahHub.dll (after DovahDamage.dll) finds it. nullptr while the feature is off; from kPostLoad while it's on (DHUB-220).
extern "C" __declspec(dllexport) const void* DovahDamage_RequestApi(std::uint32_t version)
{
    return dovah::api::Request(version);
}
