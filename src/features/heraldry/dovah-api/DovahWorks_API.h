#pragma once
// DovahWorks_API.h — the DovahWorks API for SKSE plugins (the Dwemer Sorting Engine and Reclamator).
// Header-only, no import library: DovahWorks.dll is reached by GetModuleHandle/GetProcAddress, so a mod
// that includes this still loads when DovahWorks is not installed (RequestApi returns nullptr).
//
// Served by DovahWorks 0.5.0 and later (API version 1). Same loader pattern, Result enum shape, version
// rules and threading notes as DovahMenu_API.h and DovahHub_API.h.
//
// The struct only ever grows at its end. A function added after 0.5.0 has a Has...() check below; call it first,
// because an older DovahWorks hands out a shorter struct:
//
//   if (DOVAHWORKS_API::HasSort(works)) {   // 0.7.14 and later
//       const char* json = works->SortContainerJson(0, saddlebagsRefId, R"({"why":"my mod"})");
//   }
//
//   #include "DovahWorks_API.h"
//
//   // at SKSE kPostPostLoad or kDataLoaded (every plugin DLL is loaded by then):
//   if (const auto* works = DOVAHWORKS_API::RequestApi()) {
//       const char* json = works->GetNetworksJson();   // game thread; copy it before the next call
//   }
//
// No game pointers cross the boundary. Items are FormKeys ("Skyrim.esm|0x5ACE4"); placed containers and
// machines are raw form IDs (placed refs are FF...... and have no FormKey). Every function returning
// const char* returns UTF-8 JSON that stays valid until the next call on the same thread; copy it.
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHWORKS_API_NO_LOADER to drop it) and
// the standard library.

#include <cstdint>

#ifndef DOVAHWORKS_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHWORKS_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // bad JSON, bad FormKey, unknown filter
        Duplicate = 3,        // unused
        NotFound = 4,         // network, receiver, machine or stack not found
        NoSave = 5,           // before a save is loaded
        Busy = 6,             // an item menu is open
        Refused = 7,          // the safety rules (keep list, quest item, equipped...)
        NotAvailable = 8,     // that module is off (INI) or DovahWorks.esp is missing
        WrongThread = 9,      // 0.7.14: a call that moves items now was made off the game thread
    };

    // DovahWorksApi1::hostVersionNumber of the first DovahWorks with SortContainerJson (0.7.14)
    inline constexpr std::uint32_t kHostWithSort = 714;

    struct DovahWorksApi1
    {
        std::uint32_t apiVersion;         // = kApiVersion1
        const char*   hostVersion;        // "0.5.0"
        std::uint32_t hostVersionNumber;  // MAJOR*10000 + MINOR*100 + PATCH
        bool          sortAvailable;      // [Sort] bEnabled
        bool          salvageAvailable;   // [Salvage] bEnabled and DovahWorks.esp loaded

        // ---- Sort (game thread) -------------------------------------------------------------------

        // [{"id":1,"hopper":{"id":4278194503,"name":"Dwemer Sorting Engine","cell":"Breezehome","location":"Skyrim.esm|0x18A56"},
        //   "overflow":{...}|null,"receivers":[{"id":...,"name":...,"cell":...,"categories":["Weapons"],"priority":0,"remote":false}],
        //   "restock":[{"form":"Skyrim.esm|0x1397D","name":"Iron Arrow","count":20}],"lastSummary":"Sorted 12 items: ..."}]
        const char* (*GetNetworksJson)();

        // Every stack across a network's containers: {"stacks":[{"key":"<container>:<form>:<index>","container":id,
        // "containerName":"...","form":"Skyrim.esm|0x12EB7","name":"Iron Sword","count":3,"category":"Weapons/One-handed",
        // "flags":"enchanted tempered(1.20)"}]}. filterJson: {"text":"iron","category":"Weapons"} or null.
        const char* (*GetContentsJson)(std::uint32_t networkId, const char* filterJson);

        // Moves count items of one stack (a "key" from GetContentsJson) to the player, losslessly. Queued to the
        // main thread; Ok means queued. Busy while an item menu is open.
        Result (*Withdraw)(std::uint32_t networkId, const char* stackKey, std::int32_t count);

        // Dump All from the player's inventory. networkId 0 = the network in the player's cell. filterJson:
        // {"filter":"everything"|"noConsumables"|"<INI preset name>"}. Queued; no confirmation box.
        Result (*DumpAll)(std::uint32_t networkId, const char* filterJson);

        // Sort everything in the receivers and the overflow again. Queued; no confirmation box.
        Result (*Resort)(std::uint32_t networkId);

        // [{"form":"Skyrim.esm|0x12EB7","name":"Iron Sword"}]
        const char* (*GetKeepListJson)();
        Result (*SetKeep)(const char* formKey, bool keep);

        // [{"path":"Weapons/Daggers","label":"Daggers","parent":"Weapons"}]
        const char* (*GetCategoriesJson)();
        // pathsJson: ["Weapons","Ammo/Arrows"]; an empty list unlinks the receiver
        Result (*SetReceiverCategories)(std::uint32_t receiverRef, const char* pathsJson);
        Result (*SetReceiverPriority)(std::uint32_t receiverRef, std::int32_t priority);

        // ---- Salvage (game thread) ----------------------------------------------------------------

        // [{"id":...,"name":"Dwemer Reclamator","cell":"Breezehome","tray":...,"status":"working: 40 game minutes left",
        //   "busy":true,"hoursLeft":0.66,"upgrades":["Precision Gears"],"fuelHours":0,"credit":[{"name":"Iron Ingot","amount":0.4}],
        //   "queue":[{"name":"Iron Sword","count":3}],"lastResult":"..."}]
        const char* (*GetMachinesJson)();

        // The breakdown viewer: what one item yields at the player's current skill (no upgrades).
        // {"form":...,"name":...,"mode":"salvage","reclaimable":true,"refusal":"","ratio":0.42,"outputs":[{"name":"Iron Ingot","amount":0.42}],
        //  "source":"recipe COBJ 0001A2B3","fragmentChance":0,"value":25,"yieldValue":2.9}
        const char* (*GetYieldJson)(const char* formKey);

        // The undo window: everything still in the machine goes back to the player. Queued.
        Result (*TakeBack)(std::uint32_t machineRef);
        // Request a manual preview with Reclaim / Take back / Later. Ok means the preview was queued;
        // nothing is approved or consumed until the player confirms the current contents.
        Result (*Reclaim)(std::uint32_t machineRef);

        // ---- Sorting for other plugins (0.7.14 and later: check HasSort(api) first) ------------------
        //
        // Sorts what is in one container into a home's network, now, and says what went where: the items have
        // moved when it returns. It is the same sort as closing a hopper, so the same rules hold: every stack
        // keeps its extra data (enchantments, tempering, names, poisons, ownership), an item no receiver takes
        // goes to the overflow, and equipped, favourited and quest items and anything on the keep list stay where
        // they are (listed under "keptItems"). DovahWorks shows its usual summary notification and plays its sounds.
        //
        //   networkId     a network's "id" from GetNetworksJson, or 0 for the network whose hopper is in the
        //                 container's cell (failing that, in the player's cell).
        //   containerRef  the form ID of a loaded reference with an inventory: a chest, a horse carrying
        //                 saddlebags. Not the player (use DumpAll), and not a Reclamator's or Smelter's input or a
        //                 fuel hatch (what is in those is the machine's work).
        //   optionsJson   nullptr, or an object with either or both of:
        //                   "why":   a few words for DovahWorks.log, e.g. "DovahStable saddlebags"
        //                   "forms": ["Skyrim.esm|0x12EB7", ...] to sort only those items (whole stacks; the
        //                            rest is counted under "left"). A form that isn't loaded matches nothing.
        //
        // Game thread only, with no item menu open. Returns UTF-8 JSON, valid until the next call on this thread:
        //
        //   {"ok":true,"result":0,"network":1,"moved":14,"overflow":2,"kept":1,"left":0,"countsMatch":true,
        //    "summary":"Sorted items: 14: 12 → Armoury Chest, 2 → Overflow",
        //    "destinations":[{"container":418,"name":"Armoury Chest","count":12,"overflow":false},
        //                    {"container":421,"name":"Chest","count":2,"overflow":true}],
        //    "items":[{"form":"Skyrim.esm|0x12EB7","name":"Iron Sword","count":3,"to":418,
        //              "category":"Weapons/One-handed","overflow":false}],
        //    "keptItems":[{"form":"Skyrim.esm|0xA","name":"Lockpick","count":4,"reason":"keep list"}]}
        //
        //   {"ok":false,"result":6,"error":"sort refused: an item menu is open"}
        //
        // "result" is a Result value: InvalidArgument (the player, a reference with no inventory, bad options),
        // NotFound (no such reference, or no network), NoSave, Busy (an item menu is open), Refused (a machine's
        // input, a container that isn't loaded, or the network can't sort: "error" says why, for example no
        // overflow chest is linked), NotAvailable ([Sort] is off) or WrongThread. Nothing moves unless "ok" is true.
        // "moved" counts items, "overflow" those of them that went to the overflow chest, "kept" the protected
        // items left behind. "countsMatch" is DovahWorks' own before-and-after check that nothing was lost.
        const char* (*SortContainerJson)(std::uint32_t networkId, std::uint32_t containerRef, const char* optionsJson);
    };

    // True when this DovahWorks serves SortContainerJson. Call it before using that pointer.
    inline bool HasSort(const DovahWorksApi1* api)
    {
        return api && api->apiVersion == kApiVersion1 && api->hostVersionNumber >= kHostWithSort;
    }

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHWORKS_API_NO_LOADER
    // nullptr when DovahWorks is not installed or does not serve this version.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        const HMODULE mod = GetModuleHandleW(L"DovahWorks.dll");
        if (!mod) {
            return nullptr;
        }
        using RequestFn = const void* (*)(std::uint32_t);
        const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahWorks_RequestApi"));
        return request ? request(version) : nullptr;
    }

    inline const DovahWorksApi1* RequestApi()
    {
        return static_cast<const DovahWorksApi1*>(RequestApiRaw(kApiVersion1));
    }
#endif

    // ---- SKSE messaging (push side) -----------------------------------------------------------
    //
    // DovahWorks dispatches these with SKSE::GetMessagingInterface()->Dispatch(type, data, size, nullptr), so any
    // plugin that RegisterListener("DovahWorks", ...) receives them. Data is a UTF-8 JSON string (size = length + 1).
    // All arrive on the game thread, after the work they describe has run.
    inline constexpr std::uint32_t kMsgSorted = 0x44574B01;          // 'DWK' 1 {"network":1,"summary":"Sorted 12 items: ..."}
    inline constexpr std::uint32_t kMsgSalvaged = 0x44574B02;        // 'DWK' 2 {"machine":id,"consumed":41,"dispensed":18}
    inline constexpr std::uint32_t kMsgQueueChanged = 0x44574B03;    // 'DWK' 3 {"machine":id,"tray":id}
    inline constexpr std::uint32_t kMsgNetworkChanged = 0x44574B04;  // 'DWK' 4 {} link, unlink, machines placed or packed
}
