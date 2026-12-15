#pragma once

// DovahHub as the suite's module host: the DovahHub_RequestApi export (api/DovahHub_API.h), the
// relay between a module's page and its DLL, the Dovah suite diagnostics, and DovahHub's own entries
// in DovahMenu. The registry itself is ModuleRegistry.h.

#include "ModuleRegistry.h"
#include "PreviewLifetime.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace DovahHub::ModuleHost
{
    // SKSEPlugin_Load (the game thread): game-thread-only API calls check against it.
    void MarkGameThread();
    bool OnGameThread();

    // kDataLoaded: page-only modules from PrismaUI/views/DovahHub/modules/<dir>/module.json.
    void LoadManifests();
    // kPostPostLoad and kDataLoaded (game thread): DovahHub's entries in DovahMenu, when it answers.
    void ConnectDovahMenu();
    // The open key changed (game thread).
    void SetMenuHotkey(const std::string& a_key);

    // Game thread. DovahHub opened or closed: "opened"/"closed" (and the active module tab's
    // tabShown/tabHidden) to every module, and kMsgOpened/kMsgClosed over SKSE messaging.
    void SetOpen(bool a_open);
    bool IsOpen();  // any thread
    // Game thread. The page's active tab (its data-route), from the view state it reports.
    void OnActiveRoute(const std::string& a_route);
    // Any thread: the view exists and its DOM is ready (or no longer is).
    void SetViewReady(bool a_ready);

    // For the page: [{id, tab, pageDir, version, registered: true, settings?}].
    std::string PageJson();
    // Every installed module's id, marker modules' style (for data-module gating).
    std::vector<std::string> RegisteredIds();
    std::uint64_t Generation();

    // Settings → Diagnostics → Dovah suite: [{name, dll, version, status}].
    std::string SuiteJson();
    void LogSuite();

    // Listeners (any thread; the work is queued to the game thread or a worker).
    void RejectPageCall(const char* a_payload);  // a module request overtaken by a save change
    void OnModuleCall(const char* a_payload);   // {module, request, payload, token}
    void OnModuleFiles(const char* a_payload);  // {module}: its index.html, css and js
    // {tab, token, refId (companions), name and race (bestiary)}: every module's AddSection block for
    // that tab, asked of the modules on the game thread.
    void OnModuleSections(const char* a_payload);

    // {chord, token}: which mod DovahMenu says opens with that key ("F3", "Shift+N"), and DovahMenu's own
    // key, answered to window.dovahhubKeyOwnerReply(token, {available, owner, hubKey}). available is false
    // without DovahMenu 0.2.3; an empty chord asks for hubKey only.
    void OnKeyOwner(const char* a_payload);
    // {language, description, tabDescription, tabs: [{route, name}]}: DovahHub's own tabs as the page shows
    // them, listed under DovahHub's DovahMenu row (DovahHub.<route>), and the row's text, in the page's language.
    void OnMenuText(const char* a_payload);

    // A module with that id is registered (any thread); HasModuleTab: with a tab of its own.
    bool HasModule(std::string_view a_id);
    // DHUB-240: this module's captures go to the pictures folder (DovahHub's own, or an API 1.1 module; any thread).
    bool CapturesInPictures(std::string_view a_id);
    bool HasModuleTab(std::string_view a_id);

    // SKSE messaging to listeners of "DovahHub" (game thread).
    void Dispatch(std::uint32_t a_type, const std::string& a_json);

    // DHUB-175: the UI host is chosen (kInputLoaded): the API table's host name follows, for add-ons that asked earlier.
    void HostChosen();
}

// Implemented in main.cpp, where the view and the wardrobe live. Game thread unless noted.
namespace DovahHub::Core
{
    void RunScript(const std::string& a_script);           // the in-game page (and web browsers)
    DOVAHHUB_API::Result OpenRoute(const std::string& a_route);  // open on that tab, or switch to it
    bool CoreRouteAvailable(std::string_view a_route);      // a core tab that is on in this install
    std::filesystem::path ViewDirectory();                  // PrismaUI/views/DovahHub through the Data view; any thread
    const char* HostName();                                  // "Magelight", "PrismaUI", "None"; any thread
    const char* LanguageCode();                              // DovahHub's language: "en", "de", "zh-CN"...; any thread
    std::string OpenKeyName();                               // "N"
    void OpenHub();                                          // as the hotkey does
    bool CloseHub();                                         // as Escape does; false when it wasn't open
    std::string ActorKey(std::uint32_t a_refId);             // the actor's FormKey, "" when not an actor
    std::string GameDate(double a_days);                     // a day count, in the game's calendar

    DOVAHHUB_API::Result SaveOutfit(const char* a_actor, const char* a_name, std::uint32_t* a_outId);
    DOVAHHUB_API::Result EquipOutfit(const char* a_actor, std::uint32_t a_id);
    DOVAHHUB_API::Result SetSituationOutfit(const char* a_actor, DOVAHHUB_API::Situation a_situation, std::uint32_t a_id);
    const char* GetOutfitsJson(const char* a_actor);
    // DHUB-108: a Kill Log entry's foe keys (race, and base NPC for a unique), in the API's form. Game thread.
    std::pair<std::string, std::string> BestiaryKeys(const std::string& a_name, const std::string& a_race, const std::string& a_raceKey);
    // DHUB-98: GetMapPinsJson. Game thread.
    std::string MapPinsJson(const std::string& a_world);
    // The self-test's 0.99.0 steps, {"steps":[{"step","result","detail"}]}. Game thread.
    std::string SelfTestFeaturesJson();
    // DHUB-116, 117, 120: the self-test's Wardrobe steps, by stage (0 to 3), {"steps":[...],"more":bool}. Game thread.
    std::string SelfTestWardrobeJson(int a_stage);
    std::string SelfTestPeopleJson(int a_stage);  // DHUB-125
    // DHUB-106: AddLedgerEntry. Any thread.
    DOVAHHUB_API::Result LedgerEntry(const std::string& a_module, const char* a_json);
    // DHUB-102: a phone's action waits for the game to allow it (hub/Remote.inc). Any thread; false when too many wait.
    // a_drop (DHUB-187): told why when the action is dropped without running.
    bool RemoteEnqueue(std::uint64_t a_generation, std::string a_title, std::string a_device,
        std::function<void()> a_run, std::function<void(const std::string&)> a_drop);
    // DHUB-91: the player's loadouts (DovahHub_API.h, from 0.99.0).
    DOVAHHUB_API::Result SaveLoadout(const char* a_actor, const char* a_name, std::uint32_t* a_outId);
    DOVAHHUB_API::Result EquipLoadout(const char* a_actor, std::uint32_t a_id);
    std::string LoadoutsJson(const char* a_actor);

    // Reads for other mods (DovahHub_API.h, from 0.97.0): JSON, keys in the API's form ("Skyrim.esm|0x13BAB").
    std::string BestiaryJson(std::uint32_t a_limit, std::uint32_t a_offset);
    std::string PeopleJson(std::uint32_t a_limit, std::uint32_t a_offset);
    std::string PersonJson(const char* a_key, std::uint32_t a_lines);
    std::string HomesJson();
    std::string PortraitJson(const char* a_key);
    DOVAHHUB_API::Result AddLibraryEntry(const std::string& a_module, const char* a_json);
    DOVAHHUB_API::Result RemoveLibraryEntry(const std::string& a_module, const char* a_key);
    // DHUB-273: what each would answer, keeping nothing: any thread, for a call made off the game thread.
    DOVAHHUB_API::Result CheckLibraryEntry(const std::string& a_module, const char* a_json);
    DOVAHHUB_API::Result CheckLibraryRemove(const std::string& a_module, const char* a_key);

    // DHUB-51: module creature previews (DovahHub_API.h RequestPreview to ReleasePreview). Game thread, except the
    // capture reads, which any thread may make.
    DOVAHHUB_API::Result RequestPreview(const std::string& a_module, const char* a_json, std::uint32_t* a_out);
    DOVAHHUB_API::Result ShowPreview(std::uint32_t a_handle, const char* a_element);
    DOVAHHUB_API::Result HidePreview(std::uint32_t a_handle);
    DOVAHHUB_API::Result CapturePreview(std::uint32_t a_handle, std::uint32_t a_width, std::uint32_t a_height, std::uint64_t* a_ticket);
    DOVAHHUB_API::CaptureStatus CaptureStatus(std::uint64_t a_ticket);
    std::string CaptureReason(std::uint64_t a_ticket);  // why a capture failed ("" otherwise); any thread
    const char* CapturePath(std::uint64_t a_ticket);
    // DHUB-240: the file a capture is written to (any thread): SKSE/Plugins/DovahHub/pictures/modules/<id>/<ticket>.png
    // for DovahHub's own and an API 1.1 module's, PrismaUI/views/DovahHub/modules/<id>/captures/<ticket>.png for API 1.0's.
    std::filesystem::path CaptureFile(std::uint64_t a_ticket);
    DOVAHHUB_API::Result ReleasePreview(std::uint32_t a_handle);
    // DHUB-74: DovahHub's own self-test reads the person surface back: is the preview with that handle shown and
    // drawn, how many of its shapes have a texture set, and how many of those have a_diffuse as their diffuse.
    struct SelfTestSurface
    {
        bool anyShown = false;  // something is on the person surface (perhaps hidden, kept for a quick return)
        bool onScreen = false;  // and its box is on screen, so it's drawn (DHUB-112)
        bool shown = false;     // that handle is
        bool ready = false;     // and drawn
        bool failed = false;    // the surface's last load failed
        int shapes = 0;
        int matching = 0;
    };
    SelfTestSurface ReadSelfTestSurface(std::uint32_t a_handle, std::string_view a_diffuse);
    bool SaveReady();  // any thread
    // DHUB-77: copies built from records for that module (held, retained), and the session's queue and releases.
    DovahHub::PreviewLifetime::Stats RecordCopyStats(const std::string& a_module);
}
