#pragma once
// DovahDamage_API.h - combat statistics from DovahDamage for other SKSE plugins. Header-only, no
// import library: DovahDamage.dll is reached by GetModuleHandle/GetProcAddress, so a mod that
// includes this still loads when DovahDamage is not installed (RequestApi returns nullptr).
//
// Served by DovahDamage 0.1.22 and later (API version 1). Same loader pattern, Result enum, size
// field and version rules as DovahMenu_API.h.
//
// DovahHub 0.99.36 and later have DovahDamage built in (its Damage feature) and export the same
// DovahDamage_RequestApi from DovahHub.dll; it answers nullptr while the feature is turned off.
// RequestApi asks DovahDamage.dll first, then DovahHub.dll, so this header works with either.
// This copy (DovahHub's src/api) is the one to pin from now on; it only ever grows.
//
// What it counts: every health-damage hit DovahDamage sees (Actor::HandleHealthDamage), per actor
// (damage dealt and taken, hits, kills, the last hit's source) and the player's totals. Everything
// counts from the last save load or new game; nothing is written to the save yet.
//
//   #include "DovahDamage_API.h"
//
//   if (const auto* dmg = DOVAHDAMAGE_API::RequestApi()) {
//       DOVAHDAMAGE_API::Totals t{};
//       t.size = sizeof(t);
//       if (dmg->GetTotals(&t) == DOVAHDAMAGE_API::Result::Ok) { /* t.dealt, t.taken, t.biggestHit ... */ }
//       const char* json = dmg->GetActorsJson(20);   // game thread; valid until the next frame
//   }
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHDAMAGE_API_NO_LOADER to drop it)
// and the standard library. Include CommonLib (or your precompiled header) before this header.
//
// Threads: damage arrives on several worker threads. DovahDamage queues each hit under the lock it
// already uses for capture, and the overlay's per-frame update drains that queue on the game thread
// and updates the counters there. Every call below is game-thread only. The game thread is the one
// the game's frame update runs on, as DovahHub's pump sees it (DovahHub 0.97.4+: GameThreadId), or
// RE::Main's threadID when there is no pump. From anywhere else, hand the call over with DovahHub's
// RunOnGameThread or DovahGameThread.h's Post, not SKSE's AddTask or AddUITask: in some load orders
// both run on worker threads. Calls made off the game thread return NotReady (GetActorsJson returns
// "[]"). A hit shows up in the counters on the frame after it lands.

#include <cstdint>
#include <initializer_list>

#ifndef DOVAHDAMAGE_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHDAMAGE_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;
    // 0.4.5: the save's own record (the co-save's fight history, character totals and per-race records)
    // and fight listeners. Request it with kApiVersion2; kApiVersion1 still returns the v1 table.
    inline constexpr std::uint32_t kApiVersion2 = 2;

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // nullptr out, size too small
        Duplicate = 3,        // v2: that fight listener is already added
        InvalidId = 4,        // GetActor: DovahDamage hasn't seen that actor since the load; v2: no such listener
        NotReady = 5,         // called off the game thread
    };

    // The player's side since the load. Strings are valid until the next frame; copy them.
    struct Totals
    {
        std::uint32_t size;          // = sizeof(Totals); the host fills what fits
        double dealt;                // health damage the player dealt
        double taken;                // health damage the player took
        std::uint32_t hits;          // hits dealt
        std::uint32_t hitsTaken;
        std::uint32_t kills;         // the player's hit took the target to 0 health
        float biggestHit;            // largest single hit dealt
        const char* biggestHitTarget;  // that target's name, or ""
        const char* biggestHitSource;  // weapon or spell name, or "" when the hit couldn't be matched
    };

    // One actor since the load. Strings are valid until the next frame; copy them.
    struct ActorStats
    {
        std::uint32_t size;          // = sizeof(ActorStats)
        double dealt;                // damage this actor dealt to anyone
        double taken;                // damage this actor took from anyone
        std::uint32_t hitsDealt;
        std::uint32_t hitsTaken;
        std::uint32_t kills;
        bool killed;                 // a hit took this actor to 0 health (essential NPCs count when they go down)
        const char* name;
        const char* lastHitSource;   // weapon or spell of the last hit taken, or ""
        const char* lastHitBy;       // name of whoever landed it, or ""
        float secondsSinceLastHit;   // -1 when it has never been hit
    };

    struct DovahDamageApi1
    {
        std::uint32_t apiVersion;        // = kApiVersion1
        const char* hostVersion;         // "0.1.22"
        std::uint32_t hostVersionNumber; // MAJOR*10000 + MINOR*100 + PATCH

        Result (*GetTotals)(Totals* out);

        // refFormId is the actor reference's FormID (the player is 0x14).
        Result (*GetActor)(std::uint32_t refFormId, ActorStats* out);

        // Top `limit` actors by damage dealt plus taken (at most 256 are kept; the one seen longest ago
        // makes room). Valid until the next frame:
        //   [{"formId":"0x00000014","name":"Prisoner","dealt":1290.0,"taken":310.0,"hitsDealt":41,
        //     "hitsTaken":12,"kills":3,"killed":false,"lastHitSource":"Iron Sword","lastHitBy":"Bandit",
        //     "secondsSinceLastHit":4.2}]
        const char* (*GetActorsJson)(std::uint32_t limit);

        // Zero everything. Loading a save or starting a new game does the same.
        Result (*Reset)();
    };

    // v2: this save's character, from DovahDamage's co-save, so it follows the save rather than the
    // session: loading an older save shows that save's figures.
    struct SaveTotals
    {
        std::uint32_t size;          // = sizeof(SaveTotals)
        double dealt;                // everything the player has dealt in this save
        double taken;
        std::uint64_t hits;
        std::uint64_t kills;
        std::uint32_t fights;        // fights kept (the last 25)
        std::uint32_t races;         // races in the per-race records (at most 128)
    };

    // v2, game thread: a fight has ended (the player out of combat and no hits for 5 seconds). fightJson is
    // valid during the call only; copy it:
    //   {"startDays":12.5,"date":"4E201-08-17","place":"Bleak Falls Barrow","seconds":61.0,"dealt":1210.0,
    //    "taken":140.0,"followerDealt":0.0,"hits":14,"hitsTaken":3,"kills":3,"biggestHit":96.0,
    //    "biggestHitTarget":"Draugr","biggestHitSource":"Firebolt","foes":[{"formId":1234,"name":"Draugr",
    //    "taken":420.0,"killed":true}]}
    // Dates are stored as 4E<year>-<month>-<day>.
    using FightEndedFn = void (*)(const char* fightJson, void* context);

    struct DovahDamageApi2
    {
        // v1's members, in v1's order
        std::uint32_t apiVersion;        // = kApiVersion2
        const char* hostVersion;
        std::uint32_t hostVersionNumber;
        Result (*GetTotals)(Totals* out);
        Result (*GetActor)(std::uint32_t refFormId, ActorStats* out);
        const char* (*GetActorsJson)(std::uint32_t limit);
        Result (*Reset)();

        // This save's character totals.
        Result (*GetSaveTotals)(SaveTotals* out);

        // Everything the co-save keeps, valid until the next call:
        //   {"format":1,"fights":[...],"days":[...],"records":{...},"followers":[...],"races":[...],"lifetime":{...}}
        // Fights as in FightEndedFn, newest first. "" off the game thread.
        const char* (*GetSaveJson)();

        // The per-race records (the Bestiary), most kills first, at most `limit`, valid until the next call:
        //   [{"formId":1234,"name":"Draugr","kills":12,"dealt":3400.0,"taken":610.0,"hits":88,"biggestHit":96.0,
        //     "firstKillDate":"4E201-08-17","lastSeenDays":14.2}]
        // formId is the race's FormID in the current load order. "[]" off the game thread.
        const char* (*GetRacesJson)(std::uint32_t limit);

        // Called on the game thread each time a fight ends. Up to 16 listeners; the same fn and context again
        // is Duplicate; nullptr fn is InvalidArgument, and so is a 17th.
        Result (*AddFightListener)(FightEndedFn fn, void* context);
        // InvalidId when that fn and context aren't listening.
        Result (*RemoveFightListener)(FightEndedFn fn, void* context);
    };

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHDAMAGE_API_NO_LOADER
    // nullptr when DovahDamage is not installed (on its own or in DovahHub, turned on) or does not serve
    // this version. The old DLL first, then DovahHub.dll.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        using RequestFn = const void* (*)(std::uint32_t);
        for (const wchar_t* name : { L"DovahDamage.dll", L"DovahHub.dll" }) {
            const HMODULE mod = GetModuleHandleW(name);
            if (!mod) {
                continue;
            }
            const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahDamage_RequestApi"));
            if (const void* api = request ? request(version) : nullptr) {
                return api;
            }
        }
        return nullptr;
    }

    inline const DovahDamageApi1* RequestApi()
    {
        return static_cast<const DovahDamageApi1*>(RequestApiRaw(kApiVersion1));
    }

    // nullptr before DovahDamage 0.4.5
    inline const DovahDamageApi2* RequestApi2()
    {
        return static_cast<const DovahDamageApi2*>(RequestApiRaw(kApiVersion2));
    }
#endif
}
