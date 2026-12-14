#pragma once
// DovahHub_API.h — the DovahHub module host API for SKSE plugins. Header-only, no import library:
// DovahHub.dll is reached by GetModuleHandle/GetProcAddress, so a mod that includes this still
// loads when DovahHub is not installed (RequestApi returns nullptr).
//
// Served by DovahHub 0.92.0 and later (API version 1). Same loader pattern, Result enum, size field
// and version rules as DovahMenu_API.h. DovahHub 0.95.0 appends Close, AddStoryEvent, AddSection and
// SetSettingStatus to the end of the table, and the "button", "status" and "binding" setting types: check
// hostVersionNumber before using them (Has095 below does), so a module still runs on 0.92 to 0.94.
// DovahHub 0.95.17 appends GetLanguage (HasLanguage), and the "settings" and "section" requests carry
// "language"; a module built before then never sees either and works as it did.
// DovahHub 0.96.4 sends kMsgStoryEvent, and the player's kMsgOutfitChanged names the outfit
// (HasStoryMessages). Nothing in the table changes; a module that doesn't listen sees no difference.
// DovahHub 0.97.0 appends the reads (GetBestiaryJson to RemoveLibraryEntry, HasKeepsakes), the "people"
// section tab and the "libraryOpen" request.
// DovahHub 0.97.4 appends the game-thread pump: RunOnGameThread, IsGameThread and GameThreadId (HasPump).
// DovahGameThread.h, beside this header, uses it when it's there and hooks the frame itself when it isn't.
// DovahHub 0.97.7 appends creature previews for module tabs: RequestPreview to ReleasePreview (HasPreviews),
// and the page's mod.requestPreview, mod.showPreview and mod.capturePreview.
// DovahHub 0.98.0 appends the suite self-test: RegisterSelfTest, ReportSelfTestStep and FinishSelfTest
// (HasSelfTest), run from Settings > Diagnostics > Run self-test when DovahHub.ini [Debug] bSelfTest=1.
// DovahHub 0.98.2 lets go of unused preview copies built from records, so "base" previews have no looks limit
// (HasFreedPreviews). Nothing in the table changes.
// DovahHub 0.98.3 appends GetFamilyJson (HasFamily): the spouse and children of DovahHub's Family tab, and sends
// kMsgFamilyChanged when they change.
// DovahHub 0.99.0 appends the player's loadouts (HasLoadouts), what phones may ask of a module (SetRemote, HasRemote),
// map layers and Ledger entries (AddMapLayer, AddLedgerEntry, HasAtlas), the "now" section tab, the bestiary section's
// foe keys, kMsgLoadoutChanged, and the Family page's "familyGallery" section tab (kHostWithFamilyGallery).
// DovahHub 0.99.44 gives a module's page its own prompt bar (mod.setPrompts) and capture mode (mod.capture), below and in
// MODULE-STYLE.md (kHostWithModuleInput). Nothing in the table changes.
// DovahHub 0.99.48 is API 1.1 (kApiMinor): a module that sets ModuleDesc::apiMinor = kApiMinor gets its CapturePreview
// pictures in SKSE/Plugins/DovahHub/pictures/modules/<id>/, outside DovahHub's page folder, and its page shows them with
// mod.showPicture (HasCapturesInPictures, CaptureFolder). A module built before, or one that leaves apiMinor at 0, is
// API 1.0 and keeps writing PrismaUI/views/DovahHub/modules/<id>/captures/ until it's rebuilt to ask for 1.1. Nothing in
// the table changes.
//
// DovahHub is the suite's character hub: one page with tabs grouped under People, Character,
// Journey, Collections, Integrations and Settings, drawn on Magelight UI or PrismaUI. A PrismaUI view can only be
// listened to by the DLL that created it, so a sibling mod cannot put a page of its own into DovahHub
// and talk to it directly. This API is the relay: the sibling registers a MODULE (a tab, its page
// files, and a request callback); DovahHub loads the page files into its own view, forwards the
// page's calls to the sibling's DLL, and hands the sibling a PushJson it can call to update the page.
// Every module tab goes under DovahHub's Integrations group, so name the tab after your mod.
// The sibling ships its page files inside DovahHub's view folder, under modules/<id>/, and DovahHub
// never reads the sibling's co-save: everything crosses this API as JSON.
//
//   #include "DovahHub_API.h"
//
//   // game thread; return JSON (the host copies it before you return) or nullptr for "unknown request"
//   static const char* OnStableRequest(const char* request, const char* json, void*) {
//       if (std::strcmp(request, "list") == 0) return Stable::HorsesJson();  // owned by the sibling
//       return nullptr;
//   }
//   static void OnStableEvent(const char* event, void*) { /* "opened", "closed", "tabShown", "tabHidden" */ }
//
//   // at SKSE kPostPostLoad or kDataLoaded (every plugin DLL is loaded by then):
//   if (const auto* hub = DOVAHHUB_API::RequestApi()) {
//       DOVAHHUB_API::ModuleDesc d{};
//       d.size      = sizeof(d);
//       d.id        = "stable";               // also the folder: PrismaUI/views/DovahHub/modules/stable/
//       d.tab       = "DovahStable";          // shown under Integrations
//       d.pageDir   = "modules/stable/";      // index.html, *.css, *.js, relative to DovahHub's view
//       d.version   = "0.3.0";
//       d.onRequest = &OnStableRequest;
//       d.onEvent   = &OnStableEvent;
//       hub->RegisterModule(&d, &g_stableModule);
//   }
//
//   // later, from any thread (a horse was renamed): the page's window.dovahhubModulePush("stable", json)
//   hub->PushJson(g_stableModule, R"({"renamed":{"formId":"Skyrim.esm|0x109C5","name":"Frost"}})");
//
// The page side. DovahHub reads the module's index.html, *.css and *.js (pageDir, not its
// subfolders; css and js in name order) through the game's Data view and puts them in a tab panel of
// its own. The module's scripts get one object and nothing else of DovahHub's:
//
//   const mod = window.dovahhubModule("stable");
//   mod.root                         // the tab panel element the index.html was put into
//   mod.call("list", {}).then(...)   // a Promise of your onRequest reply (parsed JSON), through the relay;
//                                    // {"error":"unknown request"} for nullptr, {"error":"no such module"}
//   mod.onPush(json => ...)          // what PushJson sent
//   mod.onEvent(name => ...)         // "tabShown", "tabHidden"
//   mod.confirm({text, yes, no, danger}).then(yes => ...)   // 0.95.1+: DovahHub's question box, works with a
//                                    // controller (window.confirm doesn't); false for cancel or B
//   mod.setPrompts([{pad, key, text, run}])  // 0.99.44+: the prompt bar while your tab is open, pad and keyboard forms;
//                                    // a prompt's run takes its pad button on your tab (never LB/RB); null gives it back
//   mod.capture({onButton, onKey, onEnd}).end()  // 0.99.44+: DovahHub acts on no press while your page reads the next
//                                    // buttons or keys itself; it ends on end(), B held 2 s, Escape, a tab change or a close
//
// Rows and buttons that should take the controller's highlight use the same .wf-* classes and plain
// <button>s as DovahHub's own tabs; the panel is an ordinary tab for LB/RB and the D-pad. MODULE-STYLE.md,
// beside this header, lists the classes, variables and rules that make a page look like part of DovahHub.
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHHUB_API_NO_LOADER to drop it)
// and the standard library. Include CommonLib (or your precompiled header) before this header.

#include <cstdint>

#ifndef DOVAHHUB_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHHUB_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;
    // API 1.1 (DovahHub 0.99.48): a module asks for it with ModuleDesc::apiMinor = kApiMinor, and its captures go to the
    // pictures folder below. 0 (the default, and every module built before): API 1.0, the page folder. It isn't set for
    // you: a module that builds the capture's file path itself must change that first (CaptureFolder below).
    inline constexpr std::uint64_t kApiMinor = 1;
    // Where DovahHub keeps the pictures it makes, relative to the game's Data folder (under Mod Organizer, overwrite's).
    // From API 1.1, GetCapturePath's path is relative to this folder; before, to the page folder (kPageFolder).
    inline constexpr const char* kPicturesFolder = "SKSE/Plugins/DovahHub/pictures/";
    inline constexpr const char* kPageFolder = "PrismaUI/views/DovahHub/";

    using ModuleId = std::uint32_t;   // 0 = invalid

    enum class Result : std::int32_t
    {
        Ok = 0,
        HostAbsent = 1,       // consumer-side only: RequestApi returned nullptr
        InvalidArgument = 2,  // nullptr desc, missing id/onRequest, tab without pageDir, bad size, id not a slug, bad JSON
        Duplicate = 3,        // a module with that id (case-insensitive) is already registered
        InvalidModule = 4,    // unknown or unregistered ModuleId
        NotReady = 5,         // the hub page does not exist yet (host UI absent, or before DOM ready)
        Busy = 6,             // OpenTab while another mod holds the host's UI mode
        NotFound = 7,         // OpenTab: no tab or module with that id; outfit calls: no such outfit or actor
        NoSave = 8,           // outfit calls before a save is loaded; OpenTab at the main menu or during a load
        Refused = 9,          // outfit calls while the actor is busy (dead, disabled, in combat, being previewed)
    };

    // ---- Modules: a sibling's tab inside DovahHub -------------------------------------------------

    // Game thread. The page asked your module something (mod.call(request, payload) on the page).
    // json is the payload as JSON text ("{}" when the page sent none). Return a JSON string the host
    // copies before you return (keep it alive until then: a static or a member is fine), or nullptr for
    // "unknown request" (the page gets {"error":"unknown request"}). A reply that isn't JSON reaches the
    // page as {"error":"bad reply"}. Do not touch the UI here, and do not call back into the host from
    // inside this callback.
    //
    // Two requests come from DovahHub itself when you called AddSettings: "settings" (reply with the
    // current values, {"<key>":value,...}) and "setting" ({"key":...,"value":...}: the player changed one).
    // From 0.95.0 also "action" ({"key":...}: the player pressed a "button" setting; reply {} or
    // {"message":"Done."}, shown beside the button) and, after AddSection, "section" ({"tab":...,"actor":...}:
    // reply with the rows to draw, see AddSection).
    using ModuleRequestFn = const char* (*)(const char* request, const char* json, void* user);

    // Game thread. event is "opened" (DovahHub opened), "closed", "tabShown" (your tab is on screen),
    // "tabHidden". tabShown is the moment to PushJson a fresh snapshot. Opening DovahHub on your tab
    // sends "opened" then "tabShown"; closing it on your tab sends "tabHidden" then "closed".
    using EventFn = void (*)(const char* event, void* user);

    struct ModuleDesc
    {
        std::uint32_t size;       // = sizeof(ModuleDesc) — forward-compat. Must cover at least onRequest;
                                  // onEvent and user are read only when size covers them
        const char* id;           // slug [a-z0-9_-], 1..32 chars: "stable", "pets", "works", "chronicle", "dfc", "wheel", "damage".
                                  // Upper case is accepted and kept as lower case (so "Stable" after "stable" is Duplicate)
        const char* tab;          // tab title as shown under Integrations, in alphabetical order: your mod's
                                  // name, "DovahStable". nullptr = no tab: a settings-only module (DovahDamage)
                                  // that exists for AddSettings and the diagnostics row
        const char* group;        // ignored: every module tab is under Integrations. Kept so the layout stays
        const char* pageDir;      // "modules/<id>/" under PrismaUI/views/DovahHub/ (index.html, *.css, *.js); the
                                  // sibling's zip ships these files; DovahHub reads them through the game's Data view.
                                  // Relative, no "..". nullptr only when tab is nullptr
        const char* version;      // "1.2.3"; shown in Settings → Diagnostics → Dovah suite; optional
        ModuleRequestFn onRequest;  // required
        EventFn onEvent;          // optional
        void* user;               // handed back to both callbacks
        bool menuRow;             // true: DovahHub adds a "DovahHub › <tab>" DovahMenu entry that opens your tab.
                                  // Set it only when your mod has no DovahMenu entry of its own (no PrismaUI view
                                  // folder or Magelight manifest of its own), or DovahMenu lists the mod twice.
                                  // Page-only modules (module.json) always get the entry. Read only when size covers it
        // ---- appended in 0.99.48 (API 1.1) ----
        // The API minor version this module is written for: kApiMinor once it reads captures from CaptureFolder and
        // its page shows them with mod.showPicture; 0 (API 1.0) otherwise. DovahHub reads it only when size covers it, so
        // a module built before (whose desc ends at menuRow) is API 1.0. 8 bytes wide so it starts after the older desc's
        // padding (offset 80 on x64), never inside it. From 1: CapturePreview saves in kPicturesFolder.
        // A page-only module asks for the same with "apiMinor": 1 in its module.json.
        std::uint64_t apiMinor = 0;
    };

    // ---- Outfits: DovahHub's Wardrobe owns follower and player outfits --------------------------
    //
    // DFC's "About what you wear..." dialogue and its NFF importer call these instead of keeping an
    // outfit system of their own. Everything is keyed by FormKey strings ("Plugin.esp|0x00F0C1") so
    // no game pointer crosses the DLL boundary.

    enum class Situation : std::uint8_t
    {
        Everyday = 0,   // adventuring: the usual outfit
        Town = 1,
        Home = 2,
        Bed = 3,
    };

    inline constexpr std::uint32_t kHostWith095 = 9500;  // PackVersion(0, 95, 0): Close to SetSettingStatus
    inline constexpr std::uint32_t kHostWithLanguage = 9517;  // PackVersion(0, 95, 17): GetLanguage
    inline constexpr std::uint32_t kHostWithStoryMessages = 9604;  // PackVersion(0, 96, 4): kMsgStoryEvent
    inline constexpr std::uint32_t kHostWithKeepsakes = 9700;  // PackVersion(0, 97, 0): GetBestiaryJson to RemoveLibraryEntry
    inline constexpr std::uint32_t kHostWithPump = 9704;  // PackVersion(0, 97, 4): RunOnGameThread, IsGameThread, GameThreadId
    inline constexpr std::uint32_t kHostWithPreviews = 9707;  // PackVersion(0, 97, 7): RequestPreview to ReleasePreview
    inline constexpr std::uint32_t kHostWithSelfTest = 9800;  // PackVersion(0, 98, 0): RegisterSelfTest, ReportSelfTestStep, FinishSelfTest
    inline constexpr std::uint32_t kHostWithFreedPreviews = 9802;  // PackVersion(0, 98, 2): no looks limit on "base" previews
    inline constexpr std::uint32_t kHostWithFamily = 9803;  // PackVersion(0, 98, 3): GetFamilyJson, kMsgFamilyChanged
    // PackVersion(0, 98, 7): AddSection on the Family page, and rows that are buttons, on any section tab.
    //   - AddSection(module, "family", title): DovahHub calls onRequest("section", ...) on the game thread each time
    //     the Family page's details show someone, with
    //     {"tab":"family","actor":"Skyrim.esm|0x13BAB","role":"spouse"|"child"|"parent","language":"en"}
    //     ("parent": another parent of a child, not a spouse). A record with no NPC isn't asked about. Older hosts
    //     return InvalidArgument for "family".
    //   - A row may carry "action", a slug [a-z0-9_-] of 1..32 chars:
    //     {"label":"Arms","value":"Edit their arms","action":"edit"}. The value is drawn as a button. A press
    //     calls onRequest("sectionAction", {"tab":...,"actor":...,"action":"edit","language":"en"}) on the game
    //     thread; reply {} or {"message":"Done."} (shown under your rows). The tab then asks for its rows again.
    //     Older hosts show the value as text.
    inline constexpr std::uint32_t kHostWithFamilySection = 9807;
    // PackVersion(0, 99, 0): SaveLoadout, EquipLoadout, GetLoadoutsJson and kMsgLoadoutChanged (the player's loadouts).
    // kMsgOutfitChanged gains the reason "loadout": a loadout that names one of the player's outfits put it on.
    inline constexpr std::uint32_t kHostWithLoadouts = 9900;
    // PackVersion(0, 99, 0): SetRemote, what a phone or tablet paired with web access may ask of your module.
    //   - Every browser call through your page's relay now carries "origin":"remote" in the payload DovahHub hands your
    //     onRequest when it came from a phone or tablet (never from the in-game page or this PC's browser).
    //   - From a phone or tablet DovahHub passes on only "settings" (your page's settings read), the reads you list, and
    //     the actions you list; anything else gets {"error":...} without reaching you.
    //   - An action runs only when that device's Actions switch is on (DovahHub's Settings), and only once the game allows
    //     it (a save loaded, no game menu open, not in dialogue); one that can't run within 5 seconds is dropped and the
    //     phone is told why. "confirm": the phone asks first. Your reply's "message" (or "error") is shown on the phone.
    //   - Actions are also the phone's quick actions on its Now page, unless "quick":false.
    inline constexpr std::uint32_t kHostWithRemote = 9900;
    // PackVersion(0, 99, 0): AddMapLayer (your layer on DovahHub's Map), AddLedgerEntry (your gold changes in the Ledger),
    // the "now" section tab (rows on a phone's Now page), and the bestiary section's foe keys:
    //   - AddSection(module, "bestiary", title)'s request gains "raceKey" (the foe's race at the kill, so a beast form
    //     is keyed under its beast race: "Skyrim.esm|0x13797") and, for a unique foe, "baseKey" (its base NPC; for a
    //     leveled unique the real NPC, never a 0xFF form), beside "actor" and "race". Both are recorded at the kill: a
    //     Kill Log entry from before 0.99.0 has neither until its next kill, and they're left out rather than guessed.
    //     Two race forms with one name (NordRace, NordRaceVampire) are separate entries. GetBestiaryJson's items carry
    //     the same "raceKey" and "baseKey" when they have them. Older hosts send neither.
    //   - AddSection(module, "now", title): while a phone or tablet has web access open, DovahHub asks onRequest("section",
    //     {"tab":"now","language":"en"}) on the game thread, at most once a second, and shows the rows on the phone's Now
    //     page. Return [] for nothing. A module that doesn't answer keeps its last rows, marked "not updated" after 5
    //     seconds. Nothing is asked while no browser is connected. Older hosts return InvalidArgument for "now".
    //   - AddSection(module, "ledger", title): when the Ledger shows Assets, DovahHub asks onRequest("section",
    //     {"tab":"ledger","language":"en"}) on the game thread. Rows of {"label":"Frost","value":1000} (a whole number
    //     of gold) are listed under your title and counted in the net worth. Older hosts return InvalidArgument.
    inline constexpr std::uint32_t kHostWithAtlas = 9900;
    // PackVersion(0, 99, 0): AddSection(module, "familyGallery", title), a block under the Family page's tree that isn't
    // about one person (DovahHeraldry's arms of everyone else given arms). The full shape is in DHR-FAMILY-GALLERY-HOOK.md.
    //   - DovahHub asks onRequest("section", {"tab":"familyGallery","language":"en"}) on the game thread (no "actor") when
    //     the Family page opens, after DovahHub's language changes, after a press, and on DovahHeraldry's kMsgArmsChanged.
    //   - Reply [{"key":"player"|"Skyrim.esm|0xA2C94","name":"Lydia","caption":"Follower","blazon":"...",
    //     "action":"edit","actionLabel":"Edit their arms"}], at most 40; [] for nothing. key and name are required; the
    //     key is what DovahHub passes to GetArmsSvg(key, "shield") to draw the shield. An action needs its label.
    //   - A press calls onRequest("sectionAction", {"tab":"familyGallery","actor":<key>,"action":...,"language":"en"});
    //     reply {} or {"message":"..."}. The gallery is then asked again.
    //   - Older hosts return InvalidArgument for "familyGallery".
    inline constexpr std::uint32_t kHostWithFamilyGallery = 9900;
    // PackVersion(0, 99, 44): the page's mod.setPrompts (a module tab's own prompt bar) and mod.capture (DovahHub acts on no
    // press while the page reads buttons itself). Page-side only; a page checks typeof mod.setPrompts === 'function'.
    inline constexpr std::uint32_t kHostWithModuleInput = 9944;

    // A module that hasn't called FinishSelfTest this many seconds after its start gets one FAIL "timed out".
    inline constexpr std::uint32_t kSelfTestTimeoutSeconds = 180;
    // Game thread. DovahHub's self-test run reached your module. runJson is
    //   {"runId":"20261112-101500","lang":"en","host":"0.98.0","hubOpen":true}
    // runId names the run (and its log file), lang is DovahHub's language, hubOpen says whether DovahHub's page
    // is on screen. Later versions may add keys: ignore the ones you don't know. Return quickly: start your
    // steps (through the pump) and report them as they finish, from any thread. It must not throw.
    using SelfTestStartFn = void (*)(const char* runJson, void* user);

    using PreviewHandle = std::uint32_t;  // 0 = none
    // A capture's state (GetCaptureStatus). Unknown: no such ticket.
    enum class CaptureStatus : std::int32_t
    {
        Pending = 0,
        Saved = 1,
        Failed = 2,
        Unknown = 3,
    };

    // Only RegisterModule, UnregisterModule and AddSettings (and from 0.95.0 AddStoryEvent, AddSection and
    // SetSettingStatus) may be called off the game thread (some loaders send kDataLoaded from a loading thread). Every call marked "Game thread" returns NotReady (and logs it)
    // when made from another thread;
    // GetOutfitsJson returns {"error":"called off the game thread"}.
    //
    // "The game thread" is the thread the game's frame update runs on, as DovahHub's pump sees it
    // (GameThreadId, from 0.97.4). Neither of SKSE's task queues is sure to reach it: in some load orders
    // AddTask runs its tasks on worker threads, in others AddUITask does, so being in a task proves nothing.
    // DovahHub calls your onRequest, onEvent and every SKSE message on the game thread.
    // To call DovahHub from your own code: call it from those callbacks, or queue the work with
    // RunOnGameThread (after HasPump), or with DovahGameThread.h beside this header, which does that for you
    // and hooks the frame itself when DovahHub isn't there. IsGameThread says whether you're on it already.
    // Never queue game work with SKSE's AddTask or AddUITask. (Before 0.97.4 DovahHub judged the game thread
    // by RE::Main::GetSingleton()->threadID.)
    struct DovahHubApi1
    {
        std::uint32_t apiVersion;        // = kApiVersion1
        const char* hostVersion;         // "0.92.0"
        std::uint32_t hostVersionNumber; // MAJOR*10000 + MINOR*100 + PATCH
        const char* host;                // "Magelight" | "PrismaUI" | "None": which UI host DovahHub found

        // Any thread, at kPostPostLoad or kDataLoaded (later works too; some loaders send kDataLoaded off the
        // game thread, so this one call is taken from any thread). Strings are copied; the desc need
        // not outlive the call. Idempotent per id: registering the same id again returns Duplicate and keeps
        // the first. The tab appears the next time DovahHub opens; the page files are loaded from pageDir then.
        Result (*RegisterModule)(const ModuleDesc* desc, ModuleId* outModule);
        // Any thread. The tab goes the next time DovahHub opens.
        Result (*UnregisterModule)(ModuleId module);

        // ANY thread. Queued to the game thread (from 0.97.4 by DovahHub's pump; before, SKSE's task
        // interface), so it is safe from a worker or from inside a game event. The page receives it as
        // window.dovahhubModulePush("<id>", json) once the view exists; before that it is dropped (NotReady).
        // The JSON is copied and checked; over 1 MiB, or not JSON, is InvalidArgument.
        Result (*PushJson)(ModuleId module, const char* json);

        // Game thread. Open DovahHub on a tab: a module id ("stable") or a core tab id: people, companions,
        // relationships, family, character, stats, milestones, wardrobe, homes, journey, library, bestiary,
        // loot, settings (and skills, inventory, magic, story, quests, map, mods when that optional module is
        // installed). DovahMenu uses this for "DovahHub › Stables" entries. Opens the hub as its hotkey would
        // when it is closed; switches tabs when it is already open. NoSave until a game is loaded and the
        // player is in the world.
        Result (*OpenTab)(const char* moduleOrTabId);

        // Any thread, once after RegisterModule (again replaces it). Adds the module's options to DovahHub's
        // Settings tab, so DovahHub becomes the suite's MCM. schemaJson: {"title":"MiniPets","settings":[
        //   {"key":"scale","label":"Card size","type":"range","min":50,"max":200,"step":10,"value":100},
        //   {"key":"clock","label":"Show the clock","type":"toggle","value":true},
        //   {"key":"style","label":"Card style","type":"choice","options":[{"value":"plain","label":"Plain"},...],"value":"plain"},
        //   {"key":"title","label":"Card title","type":"text","max":40,"value":""}]}
        // From 0.95.0 three more types:
        //   {"key":"rebuild","label":"Rebuild the list","type":"button","text":"Rebuild"}  -> onRequest "action" {"key"}
        //   {"key":"forge","label":"Forges","type":"status","value":"Starting"}            -> SetSettingStatus changes it
        //   {"key":"summon","label":"Call your horse","type":"binding","allow":"both"}       -> "setting" with the binding:
        //      {"device":"keyboard","code":34,"name":"G","shift":false,"ctrl":false,"alt":false} (code: the
        //      DirectInput scan code, as the game's own key events give it), {"device":"gamepad","button":"north",
        //      "modifier":"leftShoulder","name":"LB + Y"} (modifier "" for one button; the control names DovahHub's
        //      own open chord uses), or null when the player cleared it. "allow": "keyboard", "gamepad" or "both"
        //      (the default). Reply to "settings" with the same object to show the binding. The pad's B and
        //      Escape cancel a capture, so neither can be bound.
        // A host before 0.95.0 shows those three as text fields: send them only when Has095(hub).
        // "note" on any setting is shown under its label; options may also be plain strings. When the player
        // changes one, your onRequest gets request "setting" with {"key":...,"value":...}; you write your own
        // INI. The values shown come from your onRequest "settings" reply each time Settings opens ("value"
        // in the schema until then). From 0.95.17 the "settings" request's json is {"language":"de"}, DovahHub's
        // language, and it comes again when the player changes it. Over 64 KiB, or not JSON, is InvalidArgument.
        Result (*AddSettings)(ModuleId module, const char* schemaJson);

        // Any thread. True while the DovahHub page is on screen.
        bool (*IsOpen)();

        // ---- outfit calls (game thread; a save must be loaded) -------------------------------------
        //
        // Actor keys are FormKeys of the actor's base or reference ("Skyrim.esm|0x13BAB" for Lydia;
        // "player" for the player). Unique NPCs only: a generic NPC's outfit is shared by every copy.
        // Outfit ids are DovahHub's save-specific NPC outfit ids for NPCs, and the player's own
        // outfit ids (kept per save, in DovahHub's co-save record) for "player".

        // Save what the actor is wearing now (armour, jewellery, no quest pieces) as a named outfit in
        // DovahHub's library. An existing name (any case) is updated in place. The outfit belongs to the
        // library, not the actor: assign it with EquipOutfit or SetSituationOutfit. Pieces are matched by
        // FormKey. Done before it returns; nothing is re-equipped.
        Result (*SaveOutfit)(const char* actorKey, const char* name, std::uint32_t* outOutfitId);

        // Make the outfit the actor's usual (Everyday) outfit and dress them now. 0 = their own outfit
        // (undo DovahHub's assignment; for "player" it is InvalidArgument). Queued to the main thread;
        // returns Ok when queued, Refused when the actor is busy.
        Result (*EquipOutfit)(const char* actorKey, std::uint32_t outfitId);

        // Set the outfit for one situation. outfitId 0 = "their usual", -1 (0xFFFFFFFF) = "their own
        // outfit". DovahHub's situation tick (every 300 ms, one actor per pass) does the changing;
        // nothing is re-equipped by this call itself. For "player" a non-zero outfit also turns the
        // player's automatic outfits on, and -1 means the same as 0.
        Result (*SetSituationOutfit)(const char* actorKey, Situation situation, std::uint32_t outfitId);

        // Game thread. JSON of the library and the actor's assignments, for a dialogue menu or an importer
        // to show: {"outfits":[{"id":3,"name":"Town"}],"usual":3,"situations":{"everyday":0,"town":3,"home":0,
        // "bed":-1}}. actorKey nullptr or "" gives the library only. "player" adds "automatic":true|false.
        // {"error":"..."} for an unknown actor or before a save is loaded.
        // The host copies nothing: the pointer is valid until the next call on the game thread.
        const char* (*GetOutfitsJson)(const char* actorKey);

        // ---- appended in 0.95.0: check Has095(hub) first ----------------------------------------------

        // Game thread. Closes DovahHub as Escape would, for a mod that takes the screen next (DovahMenu
        // handing over to another menu). Ok when it was open; NotReady when it wasn't.
        //   if (DOVAHHUB_API::Has095(hub) && hub->IsOpen()) hub->Close();
        Result (*Close)();

        // Any thread; recorded on the game thread a moment later. One moment of the player's life for Your
        // Story, sent as the module sees it happen (send new happenings only: what was already true when the
        // module started is not news). eventJson, at most 4 KiB:
        //   {"key":"horse:Skyrim.esm|0x109C5:bought",   // required, 1..200 chars: one key is told once per save
        //    "kind":"joined",                           // required, below
        //    "subject":"Frost",                         // who or what, at most 120 chars
        //    "detail":"bought at Riften's stables",     // optional, at most 240 chars, after the sentence
        //    "value":0,                                 // optional, 0..1000000
        //    "date":42.5,                               // optional: game days passed when it happened (now if absent)
        //    "text":"Frost carried me out of Riften.",  // optional, at most 240 chars: your own line, used as is
        //    "photo":true}                              // optional: a Your Story picture of the moment, when the
        //                                               // player has pictures on (at most one every 20 seconds)
        // Kinds, the story category each one follows, and DovahHub's sentence (shown in the first person; the
        // player's perspective setting changes "I" and "me"):
        //   "joined"    life         "Frost joined me."
        //   "acquired"  life         "I came by Frost."           (bought, built or given)
        //   "lost"      life         "I lost Frost."              (a pet died, a horse was sold)
        //   "built"     progress     "I built a smelter."
        //   "achieved"  progress     "I achieved Master Smith."   (a rank, a title, a record)
        //   "found"     exploration  "I found the Dwemer cog."
        //   "defeated"  combat       "I defeated the Frost Troll."
        //   "note"      life         your "text" (required for this kind)
        // "text" replaces the sentence for any kind; write it in the first person or neutrally, since DovahHub
        // can't rewrite it for the third-person settings. Life moments are recorded whenever the story is on;
        // the others only while the player records that category. Ok (queued), Duplicate (that key is already
        // in this save's story), Refused (the story, or that kind's category, is off), NoSave (no game loaded),
        // InvalidModule, InvalidArgument (not JSON, no key, an unknown kind, "note" without text).
        // DovahHub 0.94 and older read these moments as milestones, so a save keeps its story if DovahHub
        // goes back a version.
        //   hub->AddStoryEvent(g_stable, R"({"key":"horse:Skyrim.esm|0x109C5","kind":"joined","subject":"Frost"})");
        Result (*AddStoryEvent)(ModuleId module, const char* eventJson);

        // Any thread. A block of your rows on one of DovahHub's own tabs: tabId "companions" (the selected
        // companion), "character" (the player) or "bestiary" (the selected foe). Each time that tab shows
        // someone, DovahHub calls your onRequest("section", {"tab":tabId,"actor":...,"language":"de"}) on the game thread and
        // draws the reply, [{"label":"Fed","value":"2 hours ago"},...] (at most 16 rows; a label at most 40
        // chars, a value at most 120), under the title. actor is the companion's FormKey ("Skyrim.esm|0xA2C94"),
        // "player", or for the bestiary the foe's name with its race beside it:
        // {"tab":"bestiary","actor":"Frost Troll","race":"Troll"}. Reply [] to show nothing for that one.
        // One block per module per tab: again changes its title; title nullptr or "" removes it.
        // InvalidArgument for another tabId or a title over 64 chars.
        //   hub->AddSection(g_pets, "companions", "Pet");
        Result (*AddSection)(ModuleId module, const char* tabId, const char* title);

        // Any thread. The text of a "status" setting (AddSettings), such as "2 forges running"; at most 200
        // chars. Shown at once while Settings is on screen, and kept for the next time it opens. NotFound
        // when the module's settings have no "status" setting with that key.
        //   hub->SetSettingStatus(g_works, "forge", "2 forges running");
        Result (*SetSettingStatus)(ModuleId module, const char* key, const char* text);

        // ---- appended in 0.95.17: check HasLanguage(hub) first -----------------------------------------

        // Any thread. DovahHub's interface language, one of the suite's codes: "en", "fr", "de", "it", "es",
        // "pl", "tr", "zh-CN", "ja", "ko". The pointer stays valid for the whole game. For text a module
        // writes outside DovahHub's requests (its own HUD lines, notifications): a module whose Language
        // setting is "Follow DovahHub" uses this. The "settings" and "section" requests carry the same code
        // as "language" (from 0.95.17), and DovahHub asks both again when the player changes its language.
        //   const char* lang = DOVAHHUB_API::HasLanguage(hub) ? hub->GetLanguage() : "en";
        const char* (*GetLanguage)();

        // ---- appended in 0.97.0: check HasKeepsakes(api) first ------------------------------------------
        // Reads of what DovahHub keeps for the loaded save. Game thread: off it they answer "" (and log it).
        // Each answer is UTF-8 JSON that lives until the next read on the same thread. Keys are in the
        // "Skyrim.esm|0x13BAB" form; "player" is the player. Lists answer {"total":N,"items":[...]}: limit 0
        // gives 100, the most is 500. Before a save is loaded, lists are empty and the others "{}".

        // The Bestiary, most kills first: {"name","race","category","kills","maxLevel",
        // "first":{"days","date","place"},"last":{...}}.
        const char* (*GetBestiaryJson)(std::uint32_t limit, std::uint32_t offset);
        // Everyone People lists: {"key","name","race","female","rank" (DovahHub's rank name, custom ranks
        // included; "" when none),"gameRank" (the game's, -4 to 4),"following","dead","met" ("talked" or "seen"),
        // "place","hold" (where they are now)}. The first read after a load scans and can take a moment.
        const char* (*GetPeopleJson)(std::uint32_t limit, std::uint32_t offset);
        // One person, as above, plus "told": the newest lines of What they told you (at most lines, at most 50;
        // text at most 240 bytes, cut on a whole character): {"text","place","date","days","kind"}. {} when
        // People doesn't list them.
        const char* (*GetPersonJson)(const char* actorKey, std::uint32_t lines);
        // The homes the player owns (unbought ones never): {"key","name","hold","holdKey","cells":[every
        // interior cell of the home],"why" ("plot","rooms","key","quest" or "confirmed")}. key is the one the
        // "home" story event carries as subjectId.
        const char* (*GetHomesJson)();
        // The picture DovahHub has of them: the one chosen for them, otherwise their automatic portrait (the
        // player: the character card picture). {"path" (absolute),"width","height","kind" ("chosen",
        // "automatic" or "card")}, PNG or JPEG at the size it was saved; {} when there's none. Never made here.
        const char* (*GetPortraitJson)(const char* actorKey);
        // A keepsake of yours on the Library's Keepsakes shelf, kept with the save (any thread):
        // {"key" (1..120, one per module per save; again = update),"title" (at most 120, in the player's
        // language),"kind" ("letter", "poster"...),"subject" (optional key),"days" (optional)}.
        // Opening it opens your tab and sends you the request "libraryOpen" {"key","language"}.
        // Ok, InvalidArgument, InvalidModule, NoSave, Refused (2000 entries already).
        Result (*AddLibraryEntry)(ModuleId module, const char* entryJson);
        Result (*RemoveLibraryEntry)(ModuleId module, const char* key);

        // ---- appended in 0.97.4: check HasPump(api) first -------------------------------------------------
        // DovahHub hooks the game's main loop where it calls the frame update (Main::Update), and runs queued
        // work there, at the start of each frame. That is the one place sure to be the game's main thread,
        // whatever SKSE's task queues do in a load order.
        //
        // Any thread. fn(ctx) runs once, on the game thread, at the start of the next frame, in posting order
        // with everything else posted there. Each frame runs what was queued when it started: work posted from
        // inside fn waits for the next frame, so nothing chains within one. Work posted before the first frame
        // (at kDataLoaded, during the first load) waits for it. fn is a plain function pointer: box what it needs
        // on the heap, pass it as ctx and free it in fn; it must not throw. If DovahHub's hook isn't running (the
        // log says why), the work waits for the game thread; it never runs on another. Ok; InvalidArgument for a
        // null fn; Busy (from 0.99.8) when thousands of jobs already wait: then fn won't run and ctx is yours.
        Result (*RunOnGameThread)(void (*fn)(void* ctx), void* ctx);
        // Any thread. True only on the thread the frame update runs on; false everywhere before the first frame.
        bool (*IsGameThread)();
        // That thread's id; 0 before the first frame, or when the hook couldn't be installed.
        std::uint32_t (*GameThreadId)();

        // ---- appended in 0.97.7: check HasPreviews(api) first ---------------------------------------------
        // Creature (or person) previews on your tab, drawn by the game as DovahHub's Companions and Character
        // pages are, and stills of them saved as PNG. Game thread: off it they return NotReady (and log it).
        // Every request, reuse, show, capture and release is logged with your module's name.
        //
        // DovahHub has one 3D surface, shared by People, Companions, Family, Wardrobe, Character and every
        // module: one preview is on screen at a time, and only while your tab is the open one. Leaving the tab
        // hides it. The copies behind previews are never freed (freeing one crashed the game's allocator); they
        // are kept for the session, which is why each module has limits:
        //   - at most 2 loaded actors whose live 3D is copied (RequestPreview answers Refused for a third);
        //     ask with "base" instead, which is never limited this way;
        //   - at most 48 different looks built from records ("base"); the same look again reuses its copy.
        // Handles are dropped on every load and when DovahHub closes: ask again after "tabShown".
        // The calls that take a handle answer NotFound for one that was dropped or released.
        //
        // json is one of:
        //   {"actor":"Skyrim.esm|0x109E3"}: that actor. Loaded nearby: a copy of its live 3D, with everything it
        //       shows now (worn saddle, runtime coat). Not loaded: a copy built from its base record and race.
        //   {"base":"Skyrim.esm|0x68D6E", "race":"...", "sex":0|1, "skin":"...", "armor":["...", ...],
        //    "overrides":[{"match":"actors\\horse\\horse", "diffuse":"textures\\MyMod\\coat.dds"}]}:
        //       built from records, for anyone, loaded or not: the race's skeleton (the base's race when "race" is
        //       left out), the skin ("skin", else the base's, else the race's), and each armour's models for that
        //       race (a saddle). An override swaps the diffuse texture of every shape whose name is "match", or
        //       whose diffuse path starts with "match" (with or without "textures\"), on the copy only. An
        //       override that matches no shape is logged, not an error. At most 8 armours and 16 overrides.
        //   Either may add "frame":"head" (start closer in; "full" is the default) and "pose":"default" (the
        //   only pose for now).
        // Ok; InvalidArgument (bad JSON, keys not in the "Plugin.esp|0x1234" form; the log says why), NotFound
        // (a record isn't in the load order, or isn't the right kind), NoSave, Refused (a limit above).
        Result (*RequestPreview)(ModuleId module, const char* json, PreviewHandle* outHandle);
        // Draws the preview in the element with that id inside your tab (letters, digits, '-' and '_'), which
        // must be on screen. It turns with the mouse (drag), the wheel and the right stick, and zooms with the
        // triggers. NotReady when DovahHub isn't open; the page skips it while your tab isn't the open one.
        // The page side does the same with mod.showPreview(element, handle) (MODULE-STYLE.md).
        Result (*ShowPreview)(PreviewHandle handle, const char* elementId);
        // Takes it off the surface. Ok when it wasn't shown.
        Result (*HidePreview)(PreviewHandle handle);
        // Saves what the shown preview looks like, at width x height pixels: the centre of the element with
        // that shape, scaled down (never up; a size bigger than the element on screen fails). 0 x 0 keeps the
        // element's size. The preview must be shown and drawn (DovahHub waits up to about ten seconds for it).
        // One capture at a time across DovahHub: Busy while another is waiting. NotReady when the handle isn't
        // the one shown. The file is kept until you delete it:
        //   - API 1.1 (a module that set ModuleDesc::apiMinor = kApiMinor, on DovahHub 0.99.48 or later; HasCapturesInPictures):
        //     modules/<id>/<ticket>.png in DovahHub's pictures folder (kPicturesFolder), outside the page folder, so under
        //     Mod Organizer nothing lands in overwrite/PrismaUI. Your page shows it with mod.showPicture(element, path).
        //   - API 1.0 (apiMinor 0, a module built before, or any module on an older DovahHub): modules/<id>/captures/<ticket>.png in
        //     DovahHub's page folder (kPageFolder); that path also works as an <img src> on your page.
        // At its start DovahHub 0.99.48 moves an API 1.1 module's older captures from the page folder to the pictures
        // folder once; a page that kept an old "modules/<id>/captures/<ticket>.png" path still shows it with showPicture.
        Result (*CapturePreview)(PreviewHandle handle, std::uint32_t width, std::uint32_t height, std::uint64_t* outTicket);
        // Any thread.
        CaptureStatus (*GetCaptureStatus)(std::uint64_t ticket);
        // Any thread. The saved file's path, "" until it's Saved. The pointer stays valid for the session. API 1.1: inside
        // the pictures folder ("modules/stable/....png"); API 1.0: inside the page folder ("modules/stable/captures/....png").
        // CaptureFolder(api, apiMinor) below says which, as a path from the game's Data folder.
        const char* (*GetCapturePath)(std::uint64_t ticket);
        // Hides it if it's shown and drops the handle. The copy stays with DovahHub for the session.
        Result (*ReleasePreview)(PreviewHandle handle);

        // ---- appended in 0.98.0: check HasSelfTest(api) first ---------------------------------------------
        // The suite self-test. Settings > Diagnostics shows "Run self-test" only when DovahHub.ini [Debug]
        // bSelfTest=1, and asks before it runs ("This changes the current save. Use a save you can throw away.").
        // A run starts DovahHub's own checks first, with its page open, then every registered module's, one at a
        // time, in alphabetical order of module id. Each module gets kSelfTestTimeoutSeconds from its start to
        // call FinishSelfTest; after that DovahHub records one FAIL "timed out" and moves on, and the module's
        // later reports answer NotReady. A module that needs the screen to itself (another menu) may Close()
        // DovahHub during its turn and OpenTab("settings") after it: the run carries on while DovahHub is closed.
        //
        // Every step becomes one line, in the shared format, in <SKSE log folder>/DovahSuite-SelfTest-<runId>.log
        // (its own file, so it survives the next start) and in DovahHub.log:
        //   SELFTEST <module id> <step> PASS|FAIL|SKIP <detail>
        //   SELFTEST <module id> DONE pass=N fail=N skip=N ms=N
        // DovahHub writes the DONE line for you from your reports. When your mod runs its self-test on its own
        // (its INI flag or command), write the same lines to your own log; ReportSelfTestStep then answers
        // NotReady and records nothing, so calling it either way is safe.
        //
        // Any thread, once per module, after RegisterModule (a module with no tab can register one too).
        // Ok; InvalidArgument (null start); InvalidModule; Duplicate (that module already has one; the first is
        // kept).
        Result (*RegisterSelfTest)(ModuleId module, SelfTestStartFn start, void* user);
        // Any thread. One step's result, while it's your module's turn:
        //   {"step":"recruit","result":"pass"|"fail"|"skip","detail":"short reason"}
        // step: 1 to 48 letters, digits, '-', '_' or '.'. detail is optional, kept to 200 characters on one line.
        // A step that can't run here (nothing to test, a feature switched off) is "skip" with the reason.
        // Ok; InvalidArgument (bad JSON, step or result; the log says why); InvalidModule; NotReady (no run is on
        // your module: a run of your own, not your turn, or after FinishSelfTest or the time-out).
        Result (*ReportSelfTestStep)(ModuleId module, const char* stepJson);
        // Any thread. Your module's run is over; DovahHub writes its DONE line and moves on to the next module.
        // Ok; InvalidModule; NotReady (no run is on your module).
        Result (*FinishSelfTest)(ModuleId module);

        // ---- from 0.98.2: check HasFreedPreviews(api) --------------------------------------------------------------
        // No new calls. The 0.97.7 limits above change for copies built from records ("base"):
        //   - there is no limit on looks: RequestPreview no longer answers Refused for the 49th;
        //   - DovahHub keeps your module's 8 most recently used looks for reuse, and lets go of older ones once no handle
        //     names them and they're off screen (about half a second later). Asking for one again builds it again.
        //   - a copy that shares skin data with the game's model cache is still kept for the session (DovahHub.log says
        //     so), because freeing it could free the cache's own data.
        // Copies of a loaded actor's live 3D ("actor") are unchanged: never freed, at most 2 actors per module.
        // Handles, ShowPreview, CapturePreview and ReleasePreview work as before.

        // ---- appended in 0.98.3: check HasFamily(api) first ------------------------------------------------------
        // Game thread. The loaded character's family as DovahHub's Family tab has it: what the player set there, and
        // what DovahHub read from marriage, Hearthfire adoption and Fertility Mode Reloaded. People the player
        // removed from Family aren't listed. kMsgFamilyChanged (below) says when to read it again.
        //   {"spouses":[{"key":"Skyrim.esm|0x13BAB","name":"Lydia","dead":false,"source":"Marriage quest"}],
        //    "children":[{"key":"Skyrim.esm|0x1A2B3","name":"Lucia","stage":"child","parentage":"adopted",
        //                 "adopted":true,"otherParent":"Skyrim.esm|0x13BAB","birthOrder":null,"dead":false,
        //                 "source":"Hearthfire"}]}
        // key: the actor, "" when the family has a child with no actor yet (a Fertility Mode baby). otherParent: the
        // child's other parent, "" when not set. stage: "baby", "child", "training", "adult" or "unspecified".
        // parentage: "biological", "adopted" or "unspecified"; adopted: taken into the household (a biological child
        // can be both). birthOrder: 1 for the eldest, when the source records it (Fertility Mode Reloaded's
        // registry), else null; children are listed eldest first where it's known, then in the order DovahHub met
        // them. source: "Manual", "Marriage quest", "Hearthfire" or "Fertility Mode Reloaded". Several spouses can be
        // listed when the player set them so.
        // {"error":"called off the game thread"} off it; {"error":"no save loaded"} before a save is in the world.
        // The pointer is valid until the next call on the game thread.
        const char* (*GetFamilyJson)();

        // ---- appended in 0.99.0: check HasLoadouts(api) first ----------------------------------------------------
        // The player's loadouts: what's in the hands (right, left, ammo, shout or power), and optionally one of the
        // player's outfits, put on first. actorKey is "player"; any other key is NotFound (follower loadouts are not
        // DovahHub's yet). Ids are kept per save, in DovahHub's co-save.
        //
        // Game thread. Save what the player holds now as a loadout with that name; an existing name (any case) is
        // updated in place, keeping its key and outfit. InvalidArgument for an empty name or when 32 are kept.
        Result (*SaveLoadout)(const char* actorKey, const char* name, std::uint32_t* outLoadoutId);
        // Game thread. Equip a loadout: queued to the game thread, one hand per frame. Ok when it's under way;
        // Busy when it can't be now (a kill move, a stagger, a swing or cast, mounted with a part that can't be used
        // mounted, another loadout still going on) and nothing changes; NotFound for an unknown id. Parts that
        // aren't carried or known are skipped. kMsgLoadoutChanged says when it's done.
        Result (*EquipLoadout)(const char* actorKey, std::uint32_t loadoutId);
        // Game thread. {"loadouts":[{"id":3,"name":"Archer","temporary":false,"key":"2","icon":1234}],"last":3}
        // icon: the form id of the right hand's item or spell (0 when none), for a picture. key: the key's name, ""
        // when none. last: the loadout last equipped. {"error":"..."} for another actor, before a save is loaded, or
        // off the game thread. The pointer is valid until the next call on the game thread.
        const char* (*GetLoadoutsJson)(const char* actorKey);

        // ---- appended in 0.99.0: check HasRemote(api) first ------------------------------------------------------
        // Any thread. What a phone or tablet may ask of your module (see kHostWithRemote above). The last call wins; "{}"
        // takes everything back. A page-only module puts the same object under "remote" in its module.json.
        //   {"reads":["status"],
        //    "actions":[{"request":"dumpAll","title":"Dump all","confirm":true,"confirmText":"Everything not worn goes in.",
        //                "payload":{"from":"phone"},"quick":true}]}
        // reads and request: [A-Za-z0-9_.-], 1..64 chars; "setting", "action" and "sectionAction" can't be reads. title: up to
        // 40 bytes, required. payload: a JSON object up to 2 KiB, sent with the request. At most 32 reads and 16 actions.
        // InvalidArgument for anything malformed (nothing changes); InvalidModule for an unknown module.
        Result (*SetRemote)(ModuleId module, const char* remoteJson);

        // ---- appended in 0.99.0: check HasAtlas(api) first ----------------------------------------------------------
        // Any thread. A layer of yours on DovahHub's Map: a switch in its layer list, titled `title`, remembered per
        // character (on until the player turns it off). layerId: [a-z0-9_-], 1..32. An empty title removes the layer.
        // While the layer is on and the Map shows a world, DovahHub asks, on the game thread,
        //   onRequest("mapLayer", {"layer":"horses","worldspace":"Skyrim.esm|0x3C","language":"en"})
        // and you answer from positions you keep, never by looking references up in the request:
        //   {"pins":[{"x":1234.5,"y":-678.9,"title":"Frost","icon":"horse","open":"stable"}],
        //    "lines":[{"points":[[x,y],[x,y]],"style":"link"}]}
        // x and y are world units in that worldspace (DovahHub projects them). icon: one of "horse", "chest", "home",
        // "camp", "flag", "person", "trophy", "star", "dot" (DovahHub draws it; no text in icons, DovahHub draws the
        // title). open: a tab id, yours or DovahHub's, opened when the pin is clicked. style: "link" (dashed) or "route".
        // At most 500 pins, 100 lines and 500 points a line; the rest is left out. When your pins move, PushJson
        // {"mapLayerChanged":"horses"} and the Map asks again. NotFound when DovahHub's Map isn't installed; carry on.
        Result (*AddMapLayer)(ModuleId module, const char* layerId, const char* title);
        // Any thread. A gold change of yours, for the Ledger. The JSON is copied and queued, and matched on the game
        // thread:
        //   {"amount":-1000,"category":"horses","note":"Bought Frost","key":"horse:Skyrim.esm|0x109C5"}
        // An entry that arrives within a moment of a gold change of that amount labels the change with your category
        // and note (the Ledger lists it under your category). One with no matching change (credits, a foal born) is
        // kept for the Ledger's Assets only. category: [a-z0-9_-], 1..32; note and key up to 120 bytes; amount: whole
        // gold, + received and - spent. InvalidArgument for anything else; NoSave before a save is loaded; Busy when
        // 64 wait.
        Result (*AddLedgerEntry)(ModuleId module, const char* entryJson);
        // Game thread. Every map layer's pins in a worldspace, from the same provider answers the Map draws (AddMapLayer),
        // so a mod describes its positions once and another mod (DovahHUD's compass) can show them too:
        //   {"worldspace":"Skyrim.esm|0x3C","layers":[{"module":"stable","layer":"horses","title":"Horses",
        //     "pins":[{"x":..,"y":..,"title":"Frost","icon":"horse","open":"stable"}],"lines":[...]}]}
        // worldspace: a root worldspace's key; nullptr or "" for the player's. Answers are kept for 2 seconds, so calling
        // it every frame asks each provider at most twice a second. {"error":"called off the game thread"} off it. The
        // pointer is valid until the next call on the game thread.
        const char* (*GetMapPinsJson)(const char* worldspace);
    };

    // True when the host serves the 0.95.0 calls (Close, AddStoryEvent, AddSection, SetSettingStatus) and
    // the "button", "status" and "binding" setting types.
    inline bool Has095(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWith095;
    }

    // True when the host serves GetLanguage (and sends "language" with "settings" and "section").
    inline bool HasLanguage(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithLanguage;
    }

    // True when the host serves GetBestiaryJson to RemoveLibraryEntry, the "people" section and "libraryOpen".
    inline bool HasKeepsakes(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithKeepsakes;
    }

    // True when the host serves RunOnGameThread, IsGameThread and GameThreadId.
    inline bool HasPump(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithPump && api->RunOnGameThread && api->IsGameThread && api->GameThreadId;
    }

    // True when the host serves RequestPreview, ShowPreview, HidePreview, CapturePreview, GetCaptureStatus,
    // GetCapturePath and ReleasePreview (and the page's mod.requestPreview, showPreview and capturePreview).
    inline bool HasPreviews(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithPreviews && api->RequestPreview && api->ReleasePreview;
    }

    // True when this host saves a module's captures in kPicturesFolder: DovahHub 0.99.48 or later, for a module that
    // registered with ModuleDesc::apiMinor = kApiMinor. An older host, or apiMinor 0, still uses the page folder.
    inline constexpr std::uint32_t kHostWithCapturesInPictures = 9948;  // PackVersion(0, 99, 48)
    inline bool HasCapturesInPictures(const DovahHubApi1* api)
    {
        return HasPreviews(api) && api->hostVersionNumber >= kHostWithCapturesInPictures;
    }
    // The folder GetCapturePath's path is relative to, from the game's Data folder: kPicturesFolder or kPageFolder.
    // a_apiMinor: what your ModuleDesc asked for (0 for API 1.0).
    //   std::string file = std::string(DOVAHHUB_API::CaptureFolder(hub, desc.apiMinor)) + hub->GetCapturePath(ticket);
    inline const char* CaptureFolder(const DovahHubApi1* api, std::uint64_t a_apiMinor)
    {
        return a_apiMinor >= 1 && HasCapturesInPictures(api) ? kPicturesFolder : kPageFolder;
    }

    // True when the host serves RegisterSelfTest, ReportSelfTestStep and FinishSelfTest.
    //   if (DOVAHHUB_API::HasSelfTest(hub)) hub->RegisterSelfTest(g_module, &StartSelfTest, nullptr);
    inline bool HasSelfTest(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithSelfTest && api->RegisterSelfTest && api->ReportSelfTestStep &&
               api->FinishSelfTest;
    }

    // True when the host lets go of unused "base" preview copies (no looks limit; see the 0.98.2 note in the table).
    inline bool HasFreedPreviews(const DovahHubApi1* api)
    {
        return HasPreviews(api) && api->hostVersionNumber >= kHostWithFreedPreviews;
    }

    // True when the host serves GetFamilyJson and sends kMsgFamilyChanged.
    inline bool HasFamily(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithFamily && api->GetFamilyJson;
    }

    // True when the host sends kMsgStoryEvent and the player's outfit fields in kMsgOutfitChanged.
    inline bool HasStoryMessages(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithStoryMessages;
    }

    // True when the host serves SaveLoadout, EquipLoadout and GetLoadoutsJson and sends kMsgLoadoutChanged.
    inline bool HasLoadouts(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithLoadouts && api->SaveLoadout && api->EquipLoadout && api->GetLoadoutsJson;
    }

    // True when the host serves AddMapLayer, AddLedgerEntry and GetMapPinsJson, the "now" and "ledger" section tabs and the
    // bestiary foe keys.
    inline bool HasAtlas(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithAtlas && api->AddMapLayer && api->AddLedgerEntry && api->GetMapPinsJson;
    }

    // True when the host serves SetRemote and tells modules a browser call came from a phone ("origin":"remote").
    inline bool HasRemote(const DovahHubApi1* api)
    {
        return api && api->hostVersionNumber >= kHostWithRemote && api->SetRemote;
    }

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHHUB_API_NO_LOADER
    // nullptr when DovahHub is not installed or does not serve this version.
    inline const void* RequestApiRaw(std::uint32_t version)
    {
        const HMODULE mod = GetModuleHandleW(L"DovahHub.dll");
        if (!mod) {
            return nullptr;
        }
        using RequestFn = const void* (*)(std::uint32_t);
        const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahHub_RequestApi"));
        return request ? request(version) : nullptr;
    }

    inline const DovahHubApi1* RequestApi()
    {
        return static_cast<const DovahHubApi1*>(RequestApiRaw(kApiVersion1));
    }
#endif

    // ---- SKSE messaging (push side) -----------------------------------------------------------
    //
    // Pull data with the table above; push events with SKSE messaging so several mods can listen.
    // DovahHub dispatches these with SKSE::GetMessagingInterface()->Dispatch(type, data, size, nullptr),
    // so any plugin that RegisterListener("DovahHub", ...) receives them. Data is a UTF-8 JSON string
    // (data = const char*, size = length + 1). All arrive on the game thread.
    inline constexpr std::uint32_t kMsgOpened = 0x44484201;         // 'DHB' 1   {}   DovahHub opened
    inline constexpr std::uint32_t kMsgClosed = 0x44484202;         // 'DHB' 2   {}   DovahHub closed
    // 'DHB' 3   {"actor":"<FormKey>"|"player","outfit":3,"situation":"town"}: Wardrobe re-dressed someone,
    // whichever path did it (the Wardrobe tab, the situation tick, a load, a cell attach, this API).
    // outfit 0 = their own outfit (or, for the player, the outfit isn't known).
    // From 0.96.4 every one has "reason": what dressed them, "wardrobe" (the Wardrobe tab), "situation"
    // (they moved, or the player's automatic outfits), "load" (a save loaded), "attach" (their cell loaded)
    // or "api" (another mod). The player's also says which of the player's outfits went on (a different
    // list from Wardrobe's): {"actor":"player","outfit":0,"situation":"home","reason":"situation",
    // "playerOutfit":2,"name":"Home clothes","how":"automatic"|"manual"}. playerOutfit 0 = what they had on
    // before an automatic change.
    inline constexpr std::uint32_t kMsgOutfitChanged = 0x44484203;
    // 'DHB' 4   reserved for "DovahHub's per-character state is ready"; not sent by API version 1.
    inline constexpr std::uint32_t kMsgSaveLoaded = 0x44484204;
    // 'DHB' 5   from 0.96.4: Your Story recorded an event (only while it's recording that event's category,
    // as the story itself does). One per event, on the game thread, after it's saved:
    //   {"id":417,"kind":"joined","category":"life","source":"stable","module":"stable",
    //    "key":"horse:Skyrim.esm|0x109C5:bought","subject":"Frost","subjectId":"","detail":"","value":0,
    //    "location":"Whiterun Stables","date":"Morndas, 17th of Last Seed","days":12.5,"text":"Frost joined me."}
    // For an event a module sent with AddStoryEvent: kind is that module's kind ("joined", "acquired", "lost",
    // "built", "achieved", "found", "defeated", "note"), source and module its id. For DovahHub's own: source
    // "dovahhub", module "", kind DovahHub's ("companion" when a follower joins, "marriage", "adoption", "home",
    // "milestone", "quest-complete", "discovery", "level", "skill", "dragon", "soul", ...). category is
    // "life", "progress", "quests", "exploration" or "combat". A milestone tier is kind "milestone" with
    // "tier" (1 = the first) and "title" (the tier's name in DovahHub's language, "Wanderer II"); value is then
    // the count it was earned at. subject is "" when there's none. text is the story's English sentence;
    // dates are the game's English. Ids only grow within a save.
    inline constexpr std::uint32_t kMsgStoryEvent = 0x44484205;
    // 'DHB' 6   from 0.98.3: the loaded character's family changed: {"reason":"edit"|"found"|"load"}. "edit": the player
    // changed Family; "found": DovahHub read a new spouse or child from the game or Fertility Mode; "load": a save was
    // loaded (or a new game started). Read GetFamilyJson again. On the game thread, at most once per change.
    inline constexpr std::uint32_t kMsgFamilyChanged = 0x44484206;
    // 'DHB' 7   from 0.99.0: a loadout finished going on:
    //   {"actor":"player","loadoutId":3,"name":"Archer","reason":"wardrobe","skipped":["Elven Dagger"]}
    // reason: "wardrobe" (the Wardrobe tab), "key" (its key or Next loadout), "api" (EquipLoadout), "remote" (web
    // access) or "restore" (a temporary loadout's hands put back on the sheathe; loadoutId 0). skipped: parts that
    // weren't carried or known. When the loadout names an outfit, that outfit's kMsgOutfitChanged comes first.
    inline constexpr std::uint32_t kMsgLoadoutChanged = 0x44484207;
}
