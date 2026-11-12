#pragma once
// DovahWheel_API.h — the DovahWheel action-wheel API for SKSE plugins. Header-only, no import
// library: DovahWheel.dll is reached by GetModuleHandle/GetProcAddress, so a mod that includes this
// still loads when DovahWheel is not installed (RequestApi returns nullptr).
//
// Same loader pattern, Result enum, size field and version rules as DovahMenu_API.h. Served by
// DovahWheel 0.1.5 and later; the master copy is src/api/DovahWheel_API.h in the DovahWheel repo.
//
// Two halves:
//
// 1. The WHEEL EDIT half mirrors the leading part of Wheeler Refined's IWheelerAPI (API_VERSION 2,
//    src/bin/API/WheelerAPI.h in c0kadam/Wheeler-Refined), in Wheeler's order and with Wheeler's
//    signatures, so a consumer written for Wheeler (DovahHub's "Add to wheel" editor, Milestone 55)
//    works against DovahWheel with one `if` swapped: try DovahWheel first, then Wheeler. The names
//    are Wheeler's; the semantics are DovahWheel's (wheels 0..15, entries 0..39, one item per entry
//    today, so itemIndex is always 0 and AddItemByFormID on a full entry replaces).
//
// 2. The ACTION REGISTRY is new. Another mod offers a wheel entry that runs its code ("Everyone
//    wait", "Call horse", "Dump All"). The slot stores the action's string id in DovahWheel's co-save,
//    so a slot whose mod is gone shows as empty instead of breaking the wheel.
//
//   #include "DovahWheel_API.h"
//
//   static void CallHorse(const char*, void*) { Stable::CallNearest(); }   // game thread, wheel closed
//
//   // at SKSE kPostPostLoad or kDataLoaded:
//   if (const auto* wheel = DOVAHWHEEL_API::RequestApi()) {
//       DOVAHWHEEL_API::ActionDesc a{};
//       a.size     = sizeof(a);
//       a.id       = "stable.call";                     // "<mod>.<action>", stored in the co-save
//       a.name     = "Call horse";
//       a.iconPath = "icons/dovahstable/horse-call.png"; // relative to DovahWheel's view, or a DovahIcons id
//       a.onUse    = &CallHorse;
//       wheel->RegisterAction(&a, &g_callHorse);
//   }
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHWHEEL_API_NO_LOADER to drop it)
// and the standard library. Include CommonLib (or your precompiled header) before this header.

#include <cstdint>

#ifndef DOVAHWHEEL_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHWHEEL_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;
    // Additions to the version-1 table, all at its end, so an older consumer sees the same leading
    // layout. A member listed below is only there when the host is at least the version named; a
    // consumer built with this header against an older host must check hostVersionNumber first.
    //   minor 1 (host 0.1.6, hostVersionNumber >= 106): GetActionsJson; "actions" in GetModelJson
    inline constexpr std::uint32_t kApiVersion1Minor = 1;
    inline constexpr std::uint32_t kHostWithActionsJson = 106;

    using ActionId = std::uint32_t;   // 0 = invalid

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // nullptr desc, missing id/onUse, bad size, id not "<mod>.<action>", index out of range
        Duplicate = 3,        // an action with that id (case-insensitive) is already registered
        InvalidAction = 4,    // unknown or unregistered ActionId
        NotReady = 5,         // before kDataLoaded, or no save loaded (wheels live in the co-save)
        Busy = 6,             // the wheel is open or in edit mode: nothing is changed while it is on screen
        NotFound = 7,         // no such wheel, entry or item
        Full = 8,             // 16 wheels, or 40 slots on this wheel
        ReadOnly = 9,         // a managed wheel (owned by another plugin through CreateManagedWheel): DovahWheel's own
                              // editor refuses to change one; the API edits any wheel, so a consumer never sees this today
    };

    // Game thread, after the wheel has closed and the game speed is restored. Run the action exactly as
    // your own hotkey would. hand is "right", "left" or "" (A / click), for actions that care.
    using UseFn = void (*)(const char* hand, void* user);

    // Game thread, optional. Return false to draw the entry greyed ("not available now": no horse yet,
    // no follower). Called when the wheel opens, once per slot that holds your action; keep it cheap.
    using AvailableFn = bool (*)(void* user);

    struct ActionDesc
    {
        std::uint32_t size;       // = sizeof(ActionDesc) — forward-compat
        const char* id;           // "<mod>.<action>", [a-z0-9_.-], 3..64 chars; stored in the co-save per slot
        const char* name;         // label the wheel draws (icons never carry text); nullptr = id
        const char* description;  // one line for the wheel's centre; optional
        const char* iconPath;     // a png/svg relative to PrismaUI/views/DovahWheel/, or "dovahicons:<id>"
                                  // for a DovahIcons render; nullptr = DovahWheel's generic action glyph
        UseFn onUse;              // required
        AvailableFn isAvailable;  // optional
        void* user;               // handed back to both callbacks
    };

    // Wheeler-compatible wheel config, for CreateManagedWheel (a wheel another plugin owns and fills).
    struct WheelConfig
    {
        std::uint32_t size;       // = sizeof(WheelConfig)
        const char* name;         // "Horses"
        const char* ownerId;      // "<mod>": the wheel is listed read-only in editors, and deleted with Unregister
        std::int32_t slotCount;   // 4..40; 0 = DovahWheel's default (20)
    };

    struct DovahWheelApi1
    {
        std::uint32_t apiVersion;        // = kApiVersion1
        const char* hostVersion;         // "0.1.5.21": VERSION plus the build number
        std::uint32_t hostVersionNumber; // MAJOR*10000 + MINOR*100 + PATCH

        // ---- Wheeler Refined's leading subset, in Wheeler's order. Game thread only. ----------------
        //
        // DovahHub looks the table up on every call and calls it only on the game thread; the same
        // rules apply here. Every edit is refused with Busy while the wheel is open or in edit mode,
        // and is saved with DovahWheel's own co-save data.

        bool (*IsInitialized)();                                   // a save is loaded and the model is ready
        bool (*IsInEditMode)();
        bool (*IsWheelOpen)();
        std::int32_t (*CreateManagedWheel)(const WheelConfig* config);   // index, or -1 (Full / Busy)
        Result (*DeleteManagedWheel)(std::int32_t wheelIndex);
        bool (*IsManagedWheel)(std::int32_t wheelIndex);
        std::int32_t (*GetWheelCount)();
        std::int32_t (*GetActiveWheelIndex)();
        Result (*SetActiveWheelIndex)(std::int32_t index);
        bool (*IsWheelEmpty)(std::int32_t wheelIndex);
        std::int32_t (*GetEntryCount)(std::int32_t wheelIndex);         // DovahWheel: slot count
        std::int32_t (*AddEntry)(std::int32_t wheelIndex);              // new empty slot's index, or -1 (40 slots, Busy)
        Result (*DeleteEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);  // only an empty slot, never below 4 (InvalidArgument otherwise)
        bool (*IsEntryEmpty)(std::int32_t wheelIndex, std::int32_t entryIndex);
        std::int32_t (*GetItemCount)(std::int32_t wheelIndex, std::int32_t entryIndex);   // 0..16 form items, excluding actions; -1 = no such slot
        // uniqueID = the piece's ExtraUniqueID for a specific worn/tempered copy, 0 = any copy. Replaces
        // the whole slot, including alternatives. Returns the item index (0), or -1.
        // Item indices enumerate forms only, starting with the selected value when it is a form.
        // Cycling a stack changes that order; callers must re-query before using an index.
        std::int32_t (*AddItemByFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::uint32_t formID, std::uint16_t uniqueID);
        Result (*RemoveItem)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);
        Result (*ClearEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);
        std::uint32_t (*GetItemFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);  // 0 = empty or an action

        // ---- Beyond Wheeler -------------------------------------------------------------------------

        // Game thread. The slot holds an action instead of an item: the action's id, or nullptr. The
        // pointer is valid until the next call on the game thread.
        const char* (*GetEntryActionId)(std::int32_t wheelIndex, std::int32_t entryIndex);
        // Game thread. Put a registered action in a slot (replaces an item). Busy while the wheel is open.
        Result (*SetEntryAction)(std::int32_t wheelIndex, std::int32_t entryIndex, const char* actionId);
        // Game thread. The wheel's name and layout, for DovahHub's "Wheels" tab. nullptr = keep.
        Result (*SetWheelText)(std::int32_t wheelIndex, const char* name, const char* layout);  // layout "square" | "circle"
        const char* (*GetWheelName)(std::int32_t wheelIndex);
        // Game thread. The whole model as JSON, for an editor that wants one read instead of many:
        // {wheels:[{name,layout,managed,owner,slots:[{formId,name}|{action,name,registered}|null]}],active,ready,
        //  actions:[...]} where actions (host 0.1.6 and later) is the same array GetActionsJson returns.
        // Host 0.7.0 adds alternatives:[...] to nonempty slots, in cycle order, excluding the selected value.
        // Generated ammunition/transformation views are not part of this personal/managed model.
        // The pointer is valid until the next call on the game thread.
        const char* (*GetModelJson)();

        // ---- Action registry ---------------------------------------------------------------------

        // Game thread, at kPostPostLoad or kDataLoaded. Strings are copied; the desc need not outlive the
        // call. Idempotent per id: the same id again returns Duplicate and keeps the first. A slot that
        // already stores this id (from an earlier session) comes back to life when the action registers.
        Result (*RegisterAction)(const ActionDesc* desc, ActionId* outAction);
        // Slots keep the id; they draw as empty until the action registers again.
        Result (*UnregisterAction)(ActionId action);
        // Update name/description/icon (nullptr = keep). The open wheel redraws on its next open.
        Result (*SetActionText)(ActionId action, const char* name, const char* description, const char* iconPath);

        // Game thread. Open the wheel as the hotkey would (DovahHub's "try it" button) or close it. A wheel
        // opened this way stays until B, Escape, a menu, or Close(); NotReady when gameplay blocks it (the log
        // says what did), Busy when it is already open.
        Result (*Open)();
        Result (*Close)();

        // ---- minor 1 (host 0.1.6): check hostVersionNumber >= kHostWithActionsJson before reading -----

        // Game thread. Every registered action, for an editor that offers them:
        // [{id,name,mod,description,iconPath}] in registration order; iconPath is the string the action
        // registered ("dovahicons:<id>", a path relative to PrismaUI/views/DovahWheel/, or "" for the
        // generic glyph). The pointer is valid until the next call on the game thread.
        const char* (*GetActionsJson)();
    };

    // nullptr-safe: the list is only served by a host that has it.
    inline const char* ActionsJson(const DovahWheelApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithActionsJson && api->GetActionsJson ? api->GetActionsJson() : nullptr;
    }

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHWHEEL_API_NO_LOADER
    // nullptr when DovahWheel is not installed or does not serve this version.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        const HMODULE mod = GetModuleHandleW(L"DovahWheel.dll");
        if (!mod) {
            return nullptr;
        }
        using RequestFn = const void* (*)(std::uint32_t);
        const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahWheel_RequestApi"));
        return request ? request(version) : nullptr;
    }

    inline const DovahWheelApi1* RequestApi()
    {
        return static_cast<const DovahWheelApi1*>(RequestApiRaw(kApiVersion1));
    }
#endif
}

// ---- Wheeler compatibility note --------------------------------------------------------------
//
// DovahWheel can ALSO export `GetWheelerAPI()` returning a Wheeler-shaped table (version 2) whose
// leading members are the same function pointers as above, so a mod written only for Wheeler
// Refined finds DovahWheel without changes. That export is optional and is NOT this header; it
// would only be added if a third-party consumer needs it, since Wheeler's table is a different
// struct (no apiVersion/hostVersion prefix) and the two must never be confused.

// ---- SKSE messaging (push side) ---------------------------------------------------------------
//
// DovahWheel dispatches with SKSE::GetMessagingInterface()->Dispatch(type, data, size, nullptr) to
// every plugin that RegisterListener("DovahWheel", ...). Data is a UTF-8 JSON string. Game thread.
//
//   kMsgOpened     = 0x44574801  'DWH' 1   {"wheel":0}
//   kMsgClosed     = 0x44574802  'DWH' 2   {}
//   kMsgEdited     = 0x44574803  'DWH' 3   {"wheel":0,"entry":4}   a slot changed (any source), for editors;
//                                           entry -1 = the wheel's structure or text changed (slot or wheel
//                                           added or removed, renamed, layout)
//   kMsgActionUsed = 0x44574804  'DWH' 4   {"action":"stable.call","hand":"right"}   sent after onUse returned
//
// The data pointer is only valid during the callback. Messages are sent on the game thread, under
// DovahWheel's own lock: a listener may call the API from inside one (the lock is recursive), but an
// edit during kMsgOpened is refused with Busy like any other while the wheel is on screen.
