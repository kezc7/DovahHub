#pragma once

#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Herald.h"

#include "api/DovahHeraldry_API.h"
#include "core/heraldry/Earned.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/Requests.h"

// DHR-48: Herald's parts, one file each, and what they share. Only Herald's own files include this; everything here is
// game thread unless its line says otherwise.
//   Herald.cpp        who the player and followers are, the request context, DovahHub's module, horses, Install
//   HeraldSettings    DovahHeraldry.ini, the Settings tab and the item names (DHR-37)
//   Drawings          the player's and followers' drawings, sent to Textures
//   Family            the spouse (DHR-21)
//   Grants            earned parts and the dragon-soul handler (DHR-20)
//   Stones            provisional first arms and the standing stone (DHR-38)
//   ArmoryFile        saved designs' file (DHR-19)
//   Api               DovahHeraldry_API.h's tables and the DLL export
//   CoSave            the co-save records
//   HeraldTesting     what the self-test drives (DHR-47)
namespace dovah::Herald::detail
{
    using namespace dovah::heraldry;

    // ---- Herald.cpp --------------------------------------------------------------------------------------------------
    extern const DOVAHHUB_API::DovahHubApi1* g_hub;
    extern DOVAHHUB_API::ModuleId            g_module;
    extern std::uint32_t                     g_game;           // SAVE-LEAK: games loaded or started, for the page
    extern RE::FormID                        g_testActor;      // DHR-47: the self-test's actor
    extern std::uint32_t                     g_stateRequests;  // DHR-47: the page's "state" requests
    extern std::map<RE::FormID, std::string> g_horseArms;      // DHR-42: whose arms each barded horse shows
    extern bool                              g_familyOnHub;    // DHR-23: DovahHub's Family page shows the family's arms
    extern std::string                       g_focus;          // DHR-23: whom the Herald tab was opened on from there
    extern bool                              g_galleryOnHub;   // DHR-53: DovahHub's Family page shows the gallery
    extern bool                              g_hubNoticeShown;  // DHR-63: the player was told DovahHub is missing

    std::string           FormKey(const RE::TESForm* a_form);
    Character             PlayerCharacter();
    Character             FollowerCharacter(std::string_view a_key);
    const RequestContext& Context();

    // ---- HeraldSettings.cpp ------------------------------------------------------------------------------------------
    extern Settings       g_settings;
    // DHR-85: the finish the API draws with, readable from any thread (g_settings is the game thread's)
    extern std::atomic<heraldry::Finish> g_apiFinish;
    std::filesystem::path IniPath();  // DHUB-215: DovahHub-Heraldry.ini, beside DovahHub.ini
    void                  SetIniPath(const std::filesystem::path& a_path);
    void            LoadSettings();
    void            ShowSettings();
    void            SaveSettings(const Settings& a_settings);
    void            NameItemsIn(std::string_view a_language);
    void            NameItems();
    // the ESP's items and their English names
    std::span<const std::pair<RE::FormID, std::string_view>> ItemNames();

    // ---- Drawings.cpp ------------------------------------------------------------------------------------------------
    extern std::vector<std::string> g_texActors;     // the followers whose textures are in use
    extern bool                     g_bardingInUse;  // the player's barding texture is drawn once wanted
    std::optional<std::string>      PlayerClothSvg();
    std::optional<std::string>      PlayerShieldSvg();
    std::optional<std::string>      PlayerCapeSvg();
    std::optional<std::string>      PlayerBardingSvg();
    std::optional<std::string>      PlayerTabardSvg();
    void                            RefreshTexture();
    std::optional<Arms>             FollowerArms(const std::string& a_key);
    void                            RefreshFollower(const std::string& a_key);

    // ---- Family.cpp --------------------------------------------------------------------------------------------------
    // the spouse as the API knows them: key, and the arms to impale. Any thread, under g_marriedLock.
    struct Married
    {
        std::string         key, name;
        std::optional<Arms> arms;
    };
    extern std::mutex             g_marriedLock;
    extern std::vector<std::pair<std::string, int>> g_children;  // DHR-21: the family's children (key, birth order), under g_marriedLock
    extern std::vector<Married>                     g_spouses;   // DHR-21: every spouse and their arms, under g_marriedLock
    extern std::optional<Married> g_married;
    std::optional<PartyMember>    Spouse();  // the family's spouse, kept for the API too
    // DHR-49: the family as DovahHub lists it (none before DovahHub 0.98.3)
    extern Family g_family;
    extern bool   g_familyTest;  // the self-test's stand-in family is in place
    void          ReadFamily();
    void          InstallFamily();  // DHUB-215: DovahHub tells Feature::FamilyChanged in-process instead

    // ---- Grants.cpp --------------------------------------------------------------------------------------------------
    extern Earned g_earned;
    extern std::vector<Hold> g_thaneUnread;  // DHR-68: from the last thane check
    extern bool   g_quietStory;  // DHR-47: the self-test's grant isn't told in Your Story
    void          GrantPart(Grant a_grant, std::string_view a_why);
    void          CheckDragonSouls();
    void          CheckSovngarde();
    void          CheckThanes();  // DHR-20, thanes
    struct ThaneRead
    {
        bool                     script = false;  // FavorJarlsMakeFriendsScript found on its quest
        std::string              why;             // why not
        std::vector<std::string> missing;         // its variables not there
        std::vector<Hold>        thane;           // the holds the player is Thane of
        std::vector<Hold>        unread;          // DHR-68: the holds with neither variable, or all when there's no script
    };
    ThaneRead     ReadThanes();
    void          CheckOffices();  // DHR-20, guild offices
    struct DeedsRead  // DHR-20, sibling deeds
    {
        bool stable = false, works = false;      // installed and answering
        bool foal = false, reclamator = false;   // what they say
    };
    DeedsRead     ReadDeeds();
    void          CheckDeedsSoon();
    std::vector<Grant> ReadOffices();
    void          InstallGrants();
    void          FeedSouls(float a_souls);  // the handler, as the event calls it

    // ---- Stones.cpp --------------------------------------------------------------------------------------------------
    extern bool g_provisionalRead;  // this save had a PROV record
    void        CheckStone();
    void        MarkOlderSave();
    void        InstallStones();

    // ---- Packs.cpp (DHR-51) -------------------------------------------------------------------------------------------
    void InstallPacks();  // reads the charge packs on a worker

    // ---- ArmoryFile.cpp ----------------------------------------------------------------------------------------------
    std::string ReadArmoryFile();
    bool        WriteArmoryFile(const std::string& a_text);

    // ---- Api.cpp -----------------------------------------------------------------------------------------------------
    const DOVAHHERALDRY_API::DovahHeraldryApi1* Table();
    const void* RequestApi(std::uint32_t a_version);  // DHUB-215: DovahHeraldry_RequestApi's answer while Heraldry runs
}
