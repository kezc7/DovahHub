#pragma once
// DFC_API.h — Dovah Follower Control's API for SKSE plugins. Header-only, no import library:
// DovahFollowerControl.dll is reached by GetModuleHandle/GetProcAddress, so a mod that includes
// this still loads when DFC is not installed (RequestApi returns nullptr).
//
// Served by DFC 0.9.0 and later (API version 1), 0.9.2 and later (version 2, which adds
// GetFollowerKind and Dismiss), 0.9.27 and later (version 3, which adds riding with the player:
// SetMemberHorse, GetMemberHorse, GetRideState and kMsgRide) and the 0.9.56 build (version 4, which adds
// IsFollowingPlayer). Same loader pattern, Result enum and version rules as the Dovah
// suite's other headers (DovahHub_API.h, DovahMenu_API.h): ask for the newest version you know and
// fall back to an older one.
//
// DFC owns the party: who is in it, their orders, formation, hand holding, combat style, homes and
// when riders mount and dismount (the horses themselves belong to DovahStable).
// Pull with the table below; listen for changes with SKSE messaging (bottom of this file). Papyrus
// mods use DFC.psc instead, which has the same commands and mod events.
//
//   #include "DFC_API.h"
//
//   // at SKSE kPostPostLoad or kDataLoaded (every plugin DLL is loaded by then):
//   if (const auto* dfc = DFC_API::RequestApi()) {
//       if (dfc->IsInParty(lydia->GetFormID())) {
//           dfc->Command(lydia->GetFormID(), DFC_API::kCommandWait);
//       }
//   }
//
//   // dismissing a companion from another mod's menu (API version 2):
//   if (const auto* dfc = DFC_API::RequestApi2()) {
//       switch (dfc->GetFollowerKind(actor->GetFormID())) {
//       case DFC_API::kFollowerMember: dfc->Dismiss(actor->GetFormID()); break;  // DFC undoes all it changed
//       case DFC_API::kFollowerOwnAI:  /* their own mod: the player parts ways in their dialogue */ break;
//       default:                       /* not DFC's: NFF or the game's DialogueFollower, as before */ break;
//       }
//   }
//
//   // and to hear about changes:
//   SKSE::GetMessagingInterface()->RegisterListener("DovahFollowerControl", [](SKSE::MessagingInterface::Message* m) {
//       if (m->type == DFC_API::kMsgJoined) { /* static_cast<const char*>(m->data) is {"actor":"0001A694"} */ }
//   });
//
// C++17. Depends only on <windows.h> (for the loader; define DFC_API_NO_LOADER to drop it) and the
// standard library. Include CommonLib (or your precompiled header) before this header.

#include <cstdint>

#ifndef DFC_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DFC_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;
    inline constexpr std::uint32_t kApiVersion2 = 2;
    inline constexpr std::uint32_t kApiVersion3 = 3;
    inline constexpr std::uint32_t kApiVersion4 = 4;

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // unknown command, form ID 0, nullptr text
        NotInParty = 3,       // a member command for someone who isn't in the party
        NotReady = 4,         // DFC is switched off (its ESP is missing, disabled or from another version)
    };

    // Command ids, the same as DFC.psc's Command*() functions. Never renumbered.
    inline constexpr std::int32_t kCommandRecruit = 1;  // the only one that works on someone outside the party
    inline constexpr std::int32_t kCommandWait = 2;
    inline constexpr std::int32_t kCommandFollow = 3;
    inline constexpr std::int32_t kCommandInventory = 4;
    inline constexpr std::int32_t kCommandDismiss = 5;
    inline constexpr std::int32_t kCommandRelax = 6;
    inline constexpr std::int32_t kCommandHome = 7;              // make the player's current spot their home
    inline constexpr std::int32_t kCommandOutfitTown = 8;        // outfits need DovahHub and a unique NPC
    inline constexpr std::int32_t kCommandOutfitAdventure = 9;
    inline constexpr std::int32_t kCommandOutfitHome = 10;
    inline constexpr std::int32_t kCommandOutfitBed = 11;
    inline constexpr std::int32_t kCommandOutfitClear = 12;
    inline constexpr std::int32_t kCommandRoleDefault = 13;      // fighting styles: their own, melee, archer, mage, stay out
    inline constexpr std::int32_t kCommandRoleMelee = 14;
    inline constexpr std::int32_t kCommandRoleArcher = 15;
    inline constexpr std::int32_t kCommandRoleMage = 16;
    inline constexpr std::int32_t kCommandRoleAvoidCombat = 17;
    inline constexpr std::int32_t kCommandTakeHand = 25;
    inline constexpr std::int32_t kCommandLetGo = 26;
    inline constexpr std::int32_t kCommandTeachLeftHand = 29;   // 0.9.28: teach the spell in the player's left hand
    inline constexpr std::int32_t kCommandTeachRightHand = 30;  //         or right hand
    inline constexpr std::int32_t kCommandTeachFromTome = 31;   //         asks which spell tome (a message box)
    inline constexpr std::int32_t kCommandForgetSpell = 32;     //         asks which taught spell to forget
                                                                //         (members and the game's own followers)
    // 18-24 and 27-28 are party-wide travel commands; use PartyCommand for those.

    // Orders, as GetPartyJson and kMsgOrderChanged report them.
    inline constexpr std::int32_t kOrderFollow = 0;
    inline constexpr std::int32_t kOrderWait = 1;
    inline constexpr std::int32_t kOrderRelax = 2;
    inline constexpr std::int32_t kOrderHome = 3;

    // Who looks after a follower, as GetFollowerKind (API version 2) reports it.
    inline constexpr std::int32_t kFollowerNone = 0;    // neither of the below: NFF's, the game's DialogueFollower's, or nobody's
    inline constexpr std::int32_t kFollowerMember = 1;  // in DFC's party: dismiss through Dismiss, never by clearing the
                                                        // teammate flag or factions yourself (DFC's slot holds them)
    inline constexpr std::int32_t kFollowerOwnAI = 2;   // comes with their own AI and quests (Serana, Inigo, ...): on the
                                                        // INI's [Party] OwnAI list, named by an ignore-token SPID file,
                                                        // carrying DFC_IgnoreToken (or NFF's nwsIgnoreToken), or held by
                                                        // another quest's alias with its own packages. DFC never recruits
                                                        // them; their own dialogue takes them on and lets them go
    inline constexpr std::int32_t kFollowerGame = 3;    // 0.9.7: following through the game's own follower system
                                                        // (CurrentFollowerFaction or DialogueFollower), shown by DFC
                                                        // as "Not imported"; dismiss them through DialogueFollower

    // Ride states (API version 3), as GetRideState, kMsgRide and GetPartyJson's "ride" report them.
    inline constexpr std::int32_t kRideNoHorse = 0;   // no horse registered for this member
    inline constexpr std::int32_t kRideOnFoot = 1;    // has a horse, walking now
    inline constexpr std::int32_t kRideMounting = 2;  // DFC asked them to mount; not on it yet
    inline constexpr std::int32_t kRideRiding = 3;    // on a horse

    struct DFCApi1
    {
        std::uint32_t apiVersion;        // = kApiVersion1
        const char*   dfcVersion;        // "0.9.0"
        std::uint32_t dfcVersionNumber;  // MAJOR*10000 + MINOR*100 + PATCH

        // Any thread.
        bool (*IsInParty)(std::uint32_t formID);

        // Any thread. Copies up to capacity member form IDs (slot order) into out and returns how
        // many members there are, so a call with capacity 0 asks for the count.
        std::uint32_t (*GetMembers)(std::uint32_t* out, std::uint32_t capacity);

        // Game thread. The party as JSON, the same document DFC's party panel draws:
        //   {"version":"0.9.0","formation":0,"spacing":1,"restStops":true,"cap":20,
        //    "members":[{"id":"0001A694","name":"Lydia","order":0,"activity":"following","role":0,
        //                "hand":false,"home":false,"health":1,"level":12,"wardrobe":true,"imported":true,...}]}
        // From 0.9.7 "members" also lists followers DFC doesn't hold ("Not imported"), after its own,
        // with "imported":false, "keeper" ("game", "own", "other"), "askOrders" and "blocked" (the
        // reason for each command they can't take). GetMembers and IsInParty stay DFC's own members.
        // From 0.9.54 (DFC-61) each also has "keeperBy": {"kind": "framework" | "managed" | "listed" | "token" |
        // "game", "name", "alias"}: what DFC found keeps them (a framework's name; the plugin and quest alias
        // that hold them; the file or token that names them). Followers with a job of their own now (a package
        // that doesn't follow the player) aren't in "members": they're in "notFollowing", [{"id", "name",
        // "role", "place", "plugin", "alias"}], role one of "steward", "housecarl", "spouse", "servant",
        // "guard", "merchant" or empty.
        // order: see kOrder*; formation 0-4: behind, beside, wedge, line, ring; spacing 0-2: close,
        // usual, far. The pointer is valid until the next call on the game thread.
        const char* (*GetPartyJson)();

        // Any thread; it runs on the next frame, so Ok means "accepted". A kCommand* id for one actor.
        Result (*Command)(std::uint32_t formID, std::int32_t command);

        // Any thread; runs on the next frame. Party-wide: "gather", "toggle-wait", "formation:<0-4>",
        // "spacing:<0-2>", "rest:<0|1>".
        Result (*PartyCommand)(const char* command);
    };

    // Version 2: version 1's table, then two more calls.
    struct DFCApi2
    {
        std::uint32_t apiVersion;  // = kApiVersion2
        const char*   dfcVersion;
        std::uint32_t dfcVersionNumber;
        bool (*IsInParty)(std::uint32_t formID);
        std::uint32_t (*GetMembers)(std::uint32_t* out, std::uint32_t capacity);
        const char* (*GetPartyJson)();
        Result (*Command)(std::uint32_t formID, std::int32_t command);
        Result (*PartyCommand)(const char* command);

        // Game thread. kFollower* for a reference's form ID; kFollowerNone for 0 or anything that isn't an actor.
        std::int32_t (*GetFollowerKind)(std::uint32_t formID);

        // Parts ways with a member, as their "We should part ways." line does: DFC releases their slot and
        // gives back their protection, fighting style, level and home, sends kMsgLeft (reason 0) and shows
        // "<name> left your party.". On the game thread it happens before this returns (IsInParty is then
        // false); from any other thread it runs on the next frame. NotInParty for anyone who isn't a member,
        // own-AI followers included; NotReady while DFC is switched off.
        Result (*Dismiss)(std::uint32_t formID);
    };

    // Version 3: version 2's table, then riding with the player. The horse owner (DovahStable) says which
    // horse each member rides; DFC mounts them when the player mounts and takes them off when the player
    // dismounts, on Wait, Relax or Home, to fight ([Riding] RiderCombat), when they're left far behind (to
    // catch them up on foot: a rider is never teleported), when the horse is cleared and when they leave.
    struct DFCApi3
    {
        std::uint32_t apiVersion;  // = kApiVersion3
        const char*   dfcVersion;
        std::uint32_t dfcVersionNumber;
        bool (*IsInParty)(std::uint32_t formID);
        std::uint32_t (*GetMembers)(std::uint32_t* out, std::uint32_t capacity);
        const char* (*GetPartyJson)();
        Result (*Command)(std::uint32_t formID, std::int32_t command);
        Result (*PartyCommand)(const char* command);
        std::int32_t (*GetFollowerKind)(std::uint32_t formID);
        Result (*Dismiss)(std::uint32_t formID);

        // Any thread; runs on the next frame. Registers (horse != 0) or clears (horse == 0) the horse a
        // member rides when the player rides. NotInParty for anyone who isn't a member (checked now);
        // NotReady while DFC is switched off. When it runs, a form that isn't an actor, or a loaded actor
        // that isn't a mount, is logged and ignored; a horse that isn't loaded yet is kept (DFC mounts
        // only a loaded horse nearby). Not saved: register again after every load (kPostLoadGame or
        // later) and whenever the horse's reference changes; register 0 when it can't be ridden.
        // Clearing the horse of someone riding takes them off it (reason "horse-cleared").
        Result (*SetMemberHorse)(std::uint32_t member, std::uint32_t horse);

        // Game thread. The registered horse's form ID, or 0.
        std::uint32_t (*GetMemberHorse)(std::uint32_t member);

        // Game thread. kRide* for a member; kRideNoHorse for anyone else.
        std::int32_t (*GetRideState)(std::uint32_t member);
    };

    // Version 4: version 3's table, then IsFollowingPlayer.
    struct DFCApi4
    {
        std::uint32_t apiVersion;  // = kApiVersion4
        const char*   dfcVersion;
        std::uint32_t dfcVersionNumber;
        bool (*IsInParty)(std::uint32_t formID);
        std::uint32_t (*GetMembers)(std::uint32_t* out, std::uint32_t capacity);
        const char* (*GetPartyJson)();
        Result (*Command)(std::uint32_t formID, std::int32_t command);
        Result (*PartyCommand)(const char* command);
        std::int32_t (*GetFollowerKind)(std::uint32_t formID);
        Result (*Dismiss)(std::uint32_t formID);
        Result (*SetMemberHorse)(std::uint32_t member, std::uint32_t horse);
        std::uint32_t (*GetMemberHorse)(std::uint32_t member);
        std::int32_t (*GetRideState)(std::uint32_t member);

        // Game thread. Whether this actor follows the player now, as DFC sees it: true for DFC's party members
        // (following, waiting or relaxing: still the player's companions) and for followers DFC doesn't hold that
        // follow the player now (their own AI, such as Serana or Inigo; the game's own follower system; another
        // framework). False for one with a job of their own now (a steward at the player's home, for one), for one
        // DFC hasn't seen near since the game loaded, and for everyone else. GetFollowerKind says who looks after a
        // follower; this says whether they're following. For a companions list: show who this says.
        bool (*IsFollowingPlayer)(std::uint32_t formID);
    };

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DFC_API_NO_LOADER
    // nullptr when DFC is not installed or does not serve this version.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        const HMODULE mod = GetModuleHandleW(L"DovahFollowerControl.dll");
        if (!mod) {
            return nullptr;
        }
        using RequestFn = const void* (*)(std::uint32_t);
        const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DFC_RequestApi"));
        return request ? request(version) : nullptr;
    }

    inline const DFCApi1* RequestApi()
    {
        return static_cast<const DFCApi1*>(RequestApiRaw(kApiVersion1));
    }

    // nullptr before DFC 0.9.2 as well; RequestApi still works there.
    inline const DFCApi2* RequestApi2()
    {
        return static_cast<const DFCApi2*>(RequestApiRaw(kApiVersion2));
    }

    // nullptr before DFC 0.9.27 as well; RequestApi2 still works there.
    inline const DFCApi3* RequestApi3()
    {
        return static_cast<const DFCApi3*>(RequestApiRaw(kApiVersion3));
    }

    // nullptr before the 0.9.56 build as well; RequestApi3 still works there.
    inline const DFCApi4* RequestApi4()
    {
        return static_cast<const DFCApi4*>(RequestApiRaw(kApiVersion4));
    }
#endif

    // ---- SKSE messaging (push side) -----------------------------------------------------------
    //
    // DFC dispatches these with SKSE::GetMessagingInterface()->Dispatch(type, data, size, nullptr), so
    // any plugin that RegisterListener("DovahFollowerControl", ...) receives them. Data is a UTF-8
    // JSON string (data = const char*, size = length + 1). All arrive on the game thread. Form IDs
    // are 8 hex digits, as in GetPartyJson.
    inline constexpr std::uint32_t kMsgJoined = 0x44464301;        // 'DFC' 1  {"actor":"0001A694"}
    inline constexpr std::uint32_t kMsgLeft = 0x44464302;          // 'DFC' 2  {"actor":"0001A694","reason":0}
                                                                   //          reason 0 dismissed, 1 died, 2 everyone released,
                                                                   //          3 handed back to their own mod (own AI, 0.9.2)
    inline constexpr std::uint32_t kMsgOrderChanged = 0x44464303;  // 'DFC' 3  {"actor":"0001A694","order":1}
    inline constexpr std::uint32_t kMsgRide = 0x44464304;          // 'DFC' 4  (0.9.27) a member's ride state changed:
                                                                   //   {"actor":"0001A694","horse":"FF000ABC","state":3,
                                                                   //    "reason":"player-mounted"}
                                                                   //   state: kRide*. reason: player-mounted,
                                                                   //   player-dismounted, combat, combat-over, order,
                                                                   //   horse-cleared, horse-dead, horse-far, catch-up,
                                                                   //   left-party, scene, gave-up, load, switched-off,
                                                                   //   or "" for a newly registered horse
}
