#pragma once
// DovahHeraldry_API.h — a character's coat of arms for other SKSE plugins (DovahStable's barding, DFC's tabards,
// DovahHub's Family page and card). Header-only, no import library: DovahHeraldry.dll is reached by
// GetModuleHandle/GetProcAddress, so a mod that includes this still loads when DovahHeraldry is not installed
// (RequestApi returns nullptr).
//
//   #include "DovahHeraldry_API.h"
//
//   if (const auto* arms = DOVAHHERALDRY_API::RequestApi()) {
//       const char* svg = arms->GetArmsSvg("player", "shield");   // nullptr: no arms yet
//   }
//
//   // and listen for edits (game thread):
//   SKSE::GetMessagingInterface()->RegisterListener("DovahHeraldry", [](SKSE::MessagingInterface::Message* m) {
//       if (m->type == DOVAHHERALDRY_API::kMsgArmsChanged) { /* {"actor":"player"} : ask again */ }
//   });
//
// Actor keys are as elsewhere in the suite: "player", or a FormKey ("Skyrim.esm|0x13BAB").
//
// DovahHub 0.99.38 and later have DovahHeraldry built in (its Heraldry feature) and export the same
// DovahHeraldry_RequestApi from DovahHub.dll; it answers nullptr while the feature is turned off. RequestApi asks
// DovahHeraldry.dll first, then DovahHub.dll, so this header works with either. The messages below then come from
// the sender "DovahHub": listen to "DovahHeraldry" and to "DovahHub" for them (the types don't clash with DovahHub's
// own). This copy (DovahHub's src/api) is the one to pin from now on; it only ever grows.
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHHERALDRY_API_NO_LOADER to drop it) and the standard
// library. Include CommonLib (or your precompiled header) before this header.

#include <cstdint>

#ifndef DOVAHHERALDRY_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHHERALDRY_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;

    struct DovahHeraldryApi1
    {
        std::uint32_t apiVersion;         // = kApiVersion1
        const char*   hostVersion;        // "0.1.0"
        std::uint32_t hostVersionNumber;  // MAJOR*10000 + MINOR*100 + PATCH

        // Any thread; pure (a string from the stored arms, no game calls), behind DovahHeraldry's own lock. The actor's
        // arms as a standalone SVG document (viewBox 0 0 200 240, no text, no scripts, no outside references), or
        // nullptr when the actor has none yet. view: "shield" (nullptr means the same); from 0.4.13, "impaled" for the
        // player or their spouse: the married couple's arms on one shield, the player's on the left (nullptr when the
        // player isn't married or has no arms yet); from 0.4.16, "achievement": the full achievement round the shield
        // (helm, mantling, torse and crest, supporters, and the motto's scroll), viewBox 0 0 600 560. Its motto is
        // never drawn: write it on the scroll yourself, from GetArmsJson's "achievement" (the scroll's middle is
        // x 300, y 500). The pointer is valid until the next call
        // on the same thread. When the player shows a banner instead of the arms (DHR-27, 0.2.0), this is the banner,
        // in the same document shape.
        const char* (*GetArmsSvg)(const char* actorKey, const char* view);

        // Any thread; same rules. The arms as data, for a mod that draws or textures them itself:
        //   {"v":1,"shape":"heater","field":"plain","tinctures":["azure"],"ordinary":"bordure",
        //    "ordinaryTincture":"argent","charge":"dragon","chargeTincture":"or","counterchanged":false,
        //    "blazon":"Azure, a dragon displayed Or, a bordure argent","code":"DH1-..."}
        // Later versions add keys as the arms model grows; unknown keys are to be ignored. nullptr when the actor has none.
        // From 0.2.0 a "kind" key says "arms" or "banner"; a banner (shown instead of the arms) has "shape", "field",
        // "colours", "layers" and "code" and no blazon.
        // From 0.4.39 (DHR-69) arms painted by hand in Custom carry "paint": 768 hex digits, a 32 x 32 grid at three bits a
        // cell (0 the field, 1 to 7 or, argent, gules, azure, vert, sable, purpure), eight cells to a little-endian 24-bit
        // word, row by row from the top left, drawn over the plain field inside the shield's outline; their blazon begins
        // "Hand-drawn arms". A mod that draws arms itself should draw it, or use GetArmsSvg or GetArmsTexture.
        const char* (*GetArmsJson)(const char* actorKey);

        // Any thread. The actor's current in-world texture as the game names it, under Data
        // ("textures\DovahHeraldry\arms\<hash>-1024.dds": BC3 with mips, 1024x1024), or nullptr when none is ready.
        // From 0.3.0 the player's "cloth" texture exists: the design they show, drawn for cloth (no light or rim; arms
        // fill it as a banner of arms, laid out 9:11, so map the whole square to a cloth of about that shape). From
        // 0.4.0 the player's "painted" texture exists too: their arms on a heater shield, cropped to the heater's box
        // (180:224, the outline touching every side; outside it, the finish's edge colour), with the finish's rim but
        // no light. Also from 0.4.0, "cape": a tall cloth (laid out 200:480) in the field's first tincture with the arms
        // as an unlit shield on its upper part. From 0.4.3 a follower's too (their key as actorKey), once something of
        // ours shows them (DHR-41); others return nullptr. finish: "cloth" (nullptr means the same), "painted" or
        // "cape". The file gets a new name on each edit and the old one is deleted, so never cache the path; listen
        // for kMsgTextureReady (its "actor" says whose).
        const char* (*GetArmsTexture)(const char* actorKey, const char* finish);
    };

    // ---- version 2 (0.4.4, DHR-42): barding for DovahStable's horses --------------------------------------------------
    // Version 1's table, then three calls. The contract: DHR-42, DovahHeraldry's barding API.
    // DovahHeraldry owns the barding (the item, its mesh and each horse's texture, live, one horse at a time);
    // DovahStable equips it and says whose arms each horse shows.
    inline constexpr std::uint32_t kApiVersion2 = 2;

    struct DovahHeraldryApi2
    {
        std::uint32_t apiVersion;         // = kApiVersion2
        const char*   hostVersion;
        std::uint32_t hostVersionNumber;
        const char* (*GetArmsSvg)(const char* actorKey, const char* view);
        const char* (*GetArmsJson)(const char* actorKey);
        // also "barding" from 0.4.4, and "tabard" from 0.4.28 (DHR-23): a square holding the tabard's front panel in
        // its left half and its back in its right, each the field with the arms as a banner of arms under the neckline,
        // trimmed in the arms' metal (DovahHeraldry's Tabard.nif maps it)
        const char* (*GetArmsTexture)(const char* actorKey, const char* finish);

        // Game thread. The barding's form, as a FormKey string: "DovahHeraldry.esp|0x80B" (biped slot 47, HorseRace).
        const char* (*GetBardingForm)();

        // Game thread. Whose arms a horse's barding shows. horse: the horse actor's form ID. actorKey: "player", or a
        // follower's key as GetArmsJson takes it ("Skyrim.esm|0xA2C94"), or nullptr / "" for no arms (the plain
        // cloth). Returns true when accepted. A horse never set shows the player's arms, and so does a follower's horse
        // while the player hasn't set that follower's arms. Kept in DovahHeraldry's co-save by the horse's form ID.
        bool (*SetHorseArms)(std::uint32_t horse, const char* actorKey);

        // Game thread. The key set for this horse, "player" by default, or "" for none.
        const char* (*GetHorseArms)(std::uint32_t horse);
    };

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHHERALDRY_API_NO_LOADER
    // nullptr when DovahHeraldry is not installed (on its own or in DovahHub, turned on) or does not serve this
    // version. The old DLL first, then DovahHub.dll.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        using RequestFn = const void* (*)(std::uint32_t);
        for (const wchar_t* name : { L"DovahHeraldry.dll", L"DovahHub.dll" }) {
            const HMODULE mod = GetModuleHandleW(name);
            if (!mod) continue;
            const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahHeraldry_RequestApi"));
            if (const void* api = request ? request(version) : nullptr) return api;
        }
        return nullptr;
    }

    inline const DovahHeraldryApi1* RequestApi() { return static_cast<const DovahHeraldryApi1*>(RequestApiRaw(kApiVersion1)); }

    // nullptr before DovahHeraldry 0.4.4
    inline const DovahHeraldryApi2* RequestApi2() { return static_cast<const DovahHeraldryApi2*>(RequestApiRaw(kApiVersion2)); }
#endif

    // ---- SKSE messaging (push side) ------------------------------------------------------------------------------
    // Dispatched with SKSE::GetMessagingInterface()->Dispatch(type, data, size, nullptr) to every listener of
    // "DovahHeraldry", or of "DovahHub" when Heraldry is built into DovahHub. Data is UTF-8 JSON (size = length + 1).
    // Always on the game thread.

    // 'DHR' 1  {"actor":"player"}: the actor's arms changed (edited, rolled, imported, or seeded on a new save).
    // Ask GetArmsSvg / GetArmsJson again; nothing is reloaded.
    inline constexpr std::uint32_t kMsgArmsChanged = 0x44485201;

    // 'DHR' 2  {"actor":"player","finish":"cloth","path":"textures\\DovahHeraldry\\arms\\....dds"}: a new in-world
    // texture is written and ready to apply (the path as GetArmsTexture gives it). Sent from 0.3.0, after each change
    // to the player's design (a moment after the last edit) and after a save loads; from 0.4.0 also with "finish":
    // "painted" for the shield's face and "cape" for the cape; from 0.4.4 "barding", from 0.4.28 "tabard".
    inline constexpr std::uint32_t kMsgTextureReady = 0x44485202;

    // 'DHR' 3  {"horse":"FF000ABC","actor":"player","path":"textures\\DovahHeraldry\\arms\\....dds"}: a barded horse's
    // texture is written and put on (DHR-42, from 0.4.4). "actor" is whose arms it shows ("player" when a follower's
    // horse falls back to the player's livery). For logs and pages; nothing needs to answer it.
    inline constexpr std::uint32_t kMsgBardingReady = 0x44485203;
}
