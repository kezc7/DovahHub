#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/ArmsStore.h"
#include "core/BannerStore.h"
#include "core/Settings.h"
#include "core/heraldry/Earned.h"
#include "core/heraldry/Family.h"
#include "core/heraldry/Generator.h"

// The Herald page's requests (docs/DESIGN.md §8) and DovahHub's (settings, setting, section), with no game calls: the
// DLL answers DovahHub's relay with this, and tools/relay answers a browser the same way, so the page can be checked
// outside the game.
namespace dovah::heraldry
{
    // DHR-41: someone in the player's party, by actor key (a reference's FormKey, "Skyrim.esm|0xA2C94")
    struct PartyMember
    {
        std::string key, name;
    };

    struct RequestContext
    {
        ArmsStore&                              store;
        std::function<Character()>              player;        // who the player is, for seeded first arms
        std::function<void(std::string_view)>   changed;       // an actor's arms changed (kMsgArmsChanged in game)
        std::function<void(std::string_view)>   log;           // a line for the log
        std::function<std::uint32_t()>          seed;          // a fresh random seed for a roll
        std::function<Settings()>               settings;      // the current settings
        std::function<void(const Settings&)>    saveSettings;  // store them (the INI) and redo what shows them
        BannerStore&                            banners;       // each actor's banner and whether it is shown (DHR-27)
        // DHR-41: who an actor is (name, race, class for the charge family, their key as the seed), and who is in the
        // player's party now (vanilla followers and DFC's)
        std::function<Character(std::string_view)> actor;
        std::function<std::vector<PartyMember>()>  party;
        // SAVE-LEAK: a number that changes each time a game is loaded or started (0 when unset). The state reply carries
        // it as "game", so the page forgets its undo history, locks and selection from another save.
        std::function<std::uint32_t()> game;
        // DHR-19: the armory file's text (empty when there is none), and writing it back (false when it couldn't be).
        // Unset: no armory.
        std::function<std::string()>                readArmory;
        std::function<bool(const std::string&)>     writeArmory;
        // DHR-21: the player's spouse, when married (game thread). Unset or nullopt: not married.
        std::function<std::optional<PartyMember>()> spouse;
        // DHR-20: what this save has earned (unset: everything)
        std::function<Earned()> earned;
        // DHR-49: the player's family from DovahHub (unset: none). When set, its first living spouse is the spouse.
        std::function<Family()> family;
        // DHR-20, augmentations: an offered canton answered, yes or no, so it isn't offered again (unset: none kept)
        std::function<void(Grant)> answer;
        // DHR-23: DovahHub's 3D preview spec for someone wearing the heraldic shield and cape with their own arms on
        // them (DovahHub_API.h RequestPreview's JSON), or nullopt when there's none to give (unset: no previews)
        // The second argument: their barded horse instead (DHR-23); {"wait":"drawing"} while its texture is drawn.
        std::function<std::optional<std::string>(std::string_view, bool)> previewSpec;
        // DHR-23, the family on DovahHub's Family page (DovahHub 0.98.7, AddSection "family"): whether that page shows
        // the family's arms (unset: no); opening the Herald tab on someone (unset: it can't be); and who it was opened
        // on, taken once ("" for nobody), for the page's next "party"
        std::function<bool()>                  familyOnHub;
        std::function<void(std::string_view)>  openFor;
        std::function<std::string()>           takeFocus;
        // DHR-53: whether DovahHub's Family page shows the gallery of everyone else's arms (DovahHub 0.99.0, AddSection
        // "familyGallery"; unset: no)
        std::function<bool()>                  galleryOnHub;
        // DHR-68: the holds whose Thane the game couldn't say (their record isn't where Skyrim.esm keeps it); the
        // Thane's canton row leaves them out (unset: none)
        std::function<std::vector<Hold>()>     thaneUnread;
        // DHR-100 (last, so the contexts filled in by position need no change): what an actor wears of ours now ("shield", "cape", "tabard", and "barding" when a horse shows their
        // arms), for the party's summary; unset outside the game
        std::function<std::vector<std::string>(std::string_view)> wearing;
    };

    // DHR-49: the spouse: the family's when it is known, else the spouse callback's
    std::optional<PartyMember> SpouseOf(const RequestContext& c);
    // DHR-49: the arms someone bears, as ArmsFor, except that a child of the family who has none of their own bears
    // the player's with their mark of birth order (DESIGN.md §10)
    std::optional<Arms> MemberArms(const RequestContext& c, std::string_view a_actor);
    // DHR-100: whether this actor bears the house livery now: a follower given nothing of their own, not the spouse or
    // a child, while the save has one and the player has arms
    bool BearsLivery(const RequestContext& c, std::string_view a_actor);

    // DHR-41: the arms an actor bears. The player's own (nullopt before they are seeded). A follower's: the player's
    // with their difference, or their own once edited (stored), or else generated from who they are (DESIGN.md §6,
    // seeded by their key, so stable without being stored).
    std::optional<Arms> ArmsFor(const ArmsStore& a_store, std::string_view a_actor, const std::function<Character()>& a_who);

    // DHR-23: "family" also answers "gallery": [{key, name, role ("me", "follower", "other"), difference, svg, blazon}],
    // everyone's arms in this save that the family's own cards don't show. When DovahHub's Family page shows the family
    // (familyOnHub), "family" answers "onHub": true with no members and no couple, and only the gallery.
    // DovahHub's Family page: "section" {tab: "family", actor, role} answers rows (who they are in the family, the
    // blazon, and buttons: "edit", and "reset" for a child with arms of their own); "sectionAction" {tab, actor, action}
    // opens the Herald tab on them (edit) or gives them the family's arms again (reset). "party" then answers "focus"
    // once: whom to show.
    // DHR-53: "section" {tab: "familyGallery"} answers the gallery as DovahHub's Family page shows it: up to 40 shields
    // {key, name, caption, blazon, action "edit", actionLabel}, no SVG (DovahHub draws each with GetArmsSvg). Its
    // "sectionAction" edit opens the Herald tab on that shield's bearer, the player included. When that page shows the
    // gallery (galleryOnHub), "family" answers "galleryOnHub": true and an empty "gallery".
    // Page: state {actor} (with "game", see RequestContext::game); render {specs, first, view} (view "chief", "chiefStrip",
    // "chiefEdge" or "centre": a close-up of where the choice is, DHR-43); set {actor, arms}; roll {arms, locks}; import {code};
    // parse {text, shape} (DHR-19: arms from a typed blazon, or {"error":"blazon", at, length}: the first word it couldn't place).
    // armory {op: "list" | "save" | "load" | "delete", name, arms} (DHR-19): list, save and delete reply with the
    // designs ({designs: [{name, blazon, arms}]}); load with the design's arms, not set (the page sets them). Errors:
    // "armory" (none, or the file couldn't be written), "name", "full" (kMaxDesigns), "missing", "arms".
    // DHR-21: state for the player has "spouse" ({key, name}, or null); party lists the spouse too ("spouse": true);
    // impaled {} is the player's arms impaled with the spouse's ({svg, blazon}, or the error "spouse" or "arms").
    // DHR-68: a Thane's canton waits for its Thane whatever Unlocks says; state has "thaneUnread", the holds (by name)
    // whose Thane the game couldn't say.
    // DHR-20: with Unlocks on, state has "toEarn" (the grants not earned yet, by name) and every arms reply "locked"
    // (those of them these arms bear already, which they keep); render's problems add
    // "locked:<grant>" for an option that needs one; set refuses arms that add a part not earned ("locked"), and roll
    // leaves such parts out. Arms that already bear a part keep it.
    // Followers (DHR-41): party lists the player and their party (and anyone whose arms are kept); difference {actor,
    // kind: "none" | "bordure" | "label" | "crescent" | "mullet" | "copy"} ("copy" stores a copy of the player's arms as
    // the follower's own); state and set take a follower's key as actor.
    // Banners (DHR-27): banner-set {actor, banner}; banner-mode {actor, mode: "heraldic" | "banner"};
    // banner-from-arms {actor}; banner-roll {banner}; banner-render {banners, first}. import also reads DH3 codes and
    // says which kind it found.
    // DovahHub: settings; setting {key, value}; section {tab, actor}. A "language" in any payload (DovahHub's, from
    // DHUB-58) is remembered for "Follow DovahHub".
    // The reply as JSON, or nullopt for a request this doesn't know (the relay then answers "unknown request").
    // Errors come back as {"error":"<code>"}: codes, not text; the page words them.
    // The player's first arms are seeded on the first state. Seeded before a standing stone is taken they are
    // provisional (DHR-38) until the player changes them with set; state reseeds them first if a stone is known by then.
    // DHR-115: the page's requests that change the save's arms or banners. Each carries the page's "game" (the state
    // reply's); one from another game is answered {error:"game"} and changes nothing. Without "game" (DovahHub's own
    // calls), it goes through as before.
    inline constexpr std::array<std::string_view, 9> kSaveChanges{ "set", "banner-set", "banner-mode", "banner-from-arms", "import", "family-reset",
                                                                   "difference", "livery", "offer" };
    bool ChangesTheSave(std::string_view a_request);

    std::optional<std::string> HandleRequest(std::string_view a_request, std::string_view a_payload, const RequestContext& a_context);

    // DHR-38: if the player's arms are provisional and a_context.player() now has a stone, seed them again for it, mark
    // them chosen, log it and report the change. True when it reseeded.
    bool ReseedForStone(const RequestContext& a_context);

    // DovahHub's AddSettings schema for these settings, in their own effective language
    std::string SettingsSchema(const Settings& a_settings);
}
