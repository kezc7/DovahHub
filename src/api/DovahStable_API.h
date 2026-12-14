#pragma once
// DovahStable_API.h — DovahStable's horses for other SKSE plugins (DovahHub's Homes and Companions tabs, DovahWheel,
// anything else). Header-only, no import library: DovahStable.dll is reached by GetModuleHandle/GetProcAddress, so a
// mod that includes this still loads when DovahStable is not installed (RequestApi returns nullptr).
//
//   if (const auto* stable = DOVAHSTABLE_API::RequestApi()) {   // at kPostPostLoad or kDataLoaded
//       const char* roster = stable->GetHorsesJson();             // game thread; copy the string
//   }
//
// Suite conventions (DovahMenu_API.h): one table per major version, Result codes, FormKey strings instead of game
// pointers, strings returned are valid until the next call on the same thread, every function names its thread.
// Horse ids are decimal strings ("12"): 64-bit, too big for JavaScript numbers.
//
// Growing the table: a function added later is appended at the end of DovahStableApi1, apiVersion stays 1, and the
// function names the hostVersionNumber it is filled from. An older DovahStable.dll hands out a shorter table, so check
// hostVersionNumber before calling an appended function (for example kHostWithHorsePicture). Nothing already in the
// table changes place or shape.
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHSTABLE_API_NO_LOADER to drop it).

#include <cstdint>

#ifndef DOVAHSTABLE_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHSTABLE_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;
    // hostVersionNumber from which an appended function is filled (DST-97)
    inline constexpr std::uint32_t kHostWithHorsePicture = 342;  // 0.3.42: GetHorsePictureJson

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // nullptr or malformed argument, unknown order
        Duplicate = 3,        // unused
        NotFound = 4,         // no horse with that id
        NoSave = 5,           // no save loaded yet
        Refused = 6,          // the horse can't do it now (dead, injured, lost, too young); see GetLastError
        Busy = 7,
    };

    struct DovahStableApi1
    {
        std::uint32_t apiVersion;         // = kApiVersion1
        const char*   hostVersion;        // "0.1.0"
        std::uint32_t hostVersionNumber;  // MAJOR*10000 + MINOR*100 + PATCH

        // Game thread. The roster: {"horses":[{uuid, name, sex, stage, coat, bond, tier, state, where, home, active,
        // look:{body, points, hair, ...}}], ...}. The same JSON the Stables page reads.
        const char* (*GetHorsesJson)();
        // Game thread. One horse's sheet: stats (current, potential as far as appraised), perks, log, lineage.
        const char* (*GetHorseJson)(const char* uuid);
        // Game thread. Stables the player rents or owns: {"stables":[{id, name, stalls, breedingStall, occupants}]}.
        const char* (*GetStablesJson)();
        // Game thread. order: "summon" | "follow" | "wait" | "stay" | "flee" | "home" | "saddlebags" | "dismiss".
        // Actor moves are queued; Ok means accepted.
        Result (*Command)(const char* uuid, const char* order);
        Result (*Rename)(const char* uuid, const char* name);
        Result (*SetActive)(const char* uuid);
        // Game thread. Coat probabilities and stat ranges for a pairing, as JSON.
        const char* (*PredictBreeding)(const char* sireUuid, const char* damUuid);
        Result (*Breed)(const char* sireUuid, const char* damUuid);
        // Game thread. The uninstall path: every horse becomes a plain actor. Asks nothing: confirm in your UI.
        Result (*ReleaseAll)();
        // Game thread. The message behind the last Refused, for showing to the player.
        const char* (*GetLastError)();

        // ---- appended: call only when hostVersionNumber is at least the one named ------------------------------------

        // DST-97, hostVersionNumber >= kHostWithHorsePicture (0.3.42). Game thread; "" on any other thread.
        // A horse's latest picture, the one its Horses card shows, for another mod to show:
        //   {"path":"SKSE/Plugins/DovahHub/pictures/modules/stable/<file>.png","width":720,"height":360,"current":true}
        // path is relative to Data, with forward slashes; width and height are the PNG's own. From 0.3.43 (DST-99) with
        // DovahHub 0.99.48 or later the pictures are in DovahHub's pictures folder, as above, and ones taken before are
        // named there once DovahHub has moved them. With an older DovahHub, and from DovahStable 0.3.42, the path is in
        // DovahHub's page folder: "PrismaUI/views/DovahHub/modules/stable/captures/<file>.png". Read Data/<path> either
        // way; don't build the path yourself. current is false when the
        // horse has changed since it was taken (coat, tack, model) or the picture was taken the way pictures were taken
        // before (DovahStable's picture version: 0.3.41 and older took them at the card's size); show such a picture as
        // an earlier one, or not at all. "{}": the horse has no picture yet. "null": no horse with that id.
        // Read the file only; never write DovahStable's files or its index.
        const char* (*GetHorsePictureJson)(const char* uuid);
    };

    // SKSE messages DovahStable dispatches to every listener (sender "DovahStable"); data is a UTF-8 JSON string.
    enum MessageType : std::uint32_t
    {
        kBorn = 'DST1',        // {"uuid","sire","dam"}
        kBondTier = 'DST2',    // {"uuid","tier"}
        kLost = 'DST3',        // {"uuid"}
        kFound = 'DST4',       // {"uuid"}
        kMigrated = 'DST5',    // {"count"}
        kRoster = 'DST6',      // {} the roster changed: re-read GetHorsesJson
        kBought = 'DST7',      // 0.3.7: a horse bought from a stablemaster, for the player or a companion:
                               // {"uuid","horse","price","rider":"player"|FormKey,"riderName","seller":reference FormKey
                               //  or "" (bought without talking to them),"sellerBase":NPC FormKey,"sellerName",
                               //  "stable":1..,"stableName","route":"market"|"dialogue","day":game days}
    };

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch) { return major * 10000 + minor * 100 + patch; }

#ifndef DOVAHSTABLE_API_NO_LOADER
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        const auto mod = GetModuleHandleW(L"DovahStable.dll");
        if (!mod) return nullptr;
        using RequestFn = const void* (*)(std::uint32_t);
        const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahStable_RequestApi"));
        return request ? request(version) : nullptr;
    }

    inline const DovahStableApi1* RequestApi() { return static_cast<const DovahStableApi1*>(RequestApiRaw(kApiVersion1)); }
#endif
}
