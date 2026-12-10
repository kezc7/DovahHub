#pragma once

#include "core/ArmsStore.h"
#include "core/BannerStore.h"
#include "core/Settings.h"
#include "core/heraldry/Earned.h"
#include "core/heraldry/Family.h"
#include "api/DovahHub_API.h"

namespace dovah::Herald
{
    ArmsStore&   Store();
    BannerStore& Banners();

    // game thread: DovahHub-Heraldry.ini's settings as they are now
    Settings CurrentSettings();
    // DHUB-215: that file (beside DovahHub.ini)
    std::filesystem::path SettingsPath();

    // kDataLoaded: the DovahHub "heraldry" module (the Herald tab)
    void Install();

    // co-save. DHUB-215: the records sit in DovahHub's co-save (WYFR) with DovahHeraldry's tags, versions and bytes,
    // and load and save whether the feature runs or not, so turning it back on finds them. A save from before the
    // merge brings its DHER chunk's records through the same LoadRecord (src/FeatureHost.cpp).
    void OnSave(SKSE::SerializationInterface* a_intfc);
    bool OwnsRecord(std::uint32_t a_type);
    void LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length);
    void LoadRecord(std::uint32_t a_type, std::uint32_t a_version, const std::vector<std::uint8_t>& a_bytes, const SKSE::SerializationInterface* a_intfc);
    bool LoadedAny();  // a record of ours was read since the last FinishLoad
    void FinishLoad();
    // before every load and a new game: the data; a_world also what the running feature set up in the world
    void Revert(bool a_world);

    // kPostLoadGame and kNewGame: the player's in-world texture for this save (DHR-29), and the banner in the home
    // the player stands in (DHR-32)
    void OnGameLoaded();

    // DHR-41: an actor's key ("player", or their reference's FormKey "Skyrim.esm|0xA2C94"); empty for one with none
    // (an actor made at run time)
    std::string KeyOf(const RE::Actor* a_actor);
    RE::Actor*  ActorOf(std::string_view a_key);

    // Game thread. A follower's textures are drawn only once something of ours shows them (the shield or cape they
    // wear, a standing banner of theirs): this asks for them, and keeps them drawn as their arms or the player's change.
    void UseTextures(const std::string& a_key);

    // DHR-42: whose arms a horse's barding shows. SetHorseArms takes "player", a follower's key or "" (none); a horse
    // never set shows the player's. BardingKey is the key whose textures it shows now: the one set, or "player" when
    // that follower's arms were never set (the liege's livery), or "" for none. Game thread.
    bool        SetHorseArms(RE::FormID a_horse, std::string_view a_key);
    std::string GetHorseArms(RE::FormID a_horse);
    std::string BardingKey(RE::FormID a_horse);

    // DHR-47: what the self-test (SelfTest.cpp) drives and reads. Game thread, and only while it runs.
    namespace Testing
    {
        // The self-test's spawned actor goes by this key: an actor made at run time has no FormKey of its own.
        inline constexpr std::string_view kActorKey = "selftest";
        void SetTestActor(RE::FormID a_actor);  // 0: none

        const DOVAHHUB_API::DovahHubApi1* Hub();
        DOVAHHUB_API::ModuleId            Module();
        // DHR-63: with no DovahHub, whether the one-time notice was shown in game this session
        bool HubNoticeShown();

        // a module request, as the Herald tab sends it
        std::string Request(std::string_view a_request, std::string_view a_json);
        // how many "state" requests the page has sent this session
        std::uint32_t StateRequests();
        // the arms changed, as a set request tells it: textures, followers and other mods
        void Changed(std::string_view a_actor);

        // the player's drawing for each texture kind
        std::optional<std::string> PlayerSvg(int a_kind);
        bool                       BardingInUse();
        void                       SetBardingInUse(bool a_inUse);  // false forgets the player's barding texture
        void                       ForgetActor(const std::string& a_key);  // their textures too

        // DHR-37: the items named in a language; the mismatches as "Heraldic Shield: wanted X, has Y", empty when all match
        void        NameItems(std::string_view a_language);
        std::string CheckNames(std::string_view a_language);

        // DHR-21: the real lookup (as a load does), and a spouse put in its place for the API's impaled view
        std::optional<std::string> LookUpSpouse();  // the spouse's name, or nullopt
        void                       SetSpouse(const std::string& a_key, const std::string& a_name);
        // DHR-49: a stand-in family in place of DovahHub's, or nullopt for DovahHub's again; what DovahHub lists ("" before
        // 0.98.3); the arms someone bears as the family gives them
        void                          UseFamily(const std::optional<heraldry::Family>& a_family);
        std::string                   FamilySummary();
        std::optional<heraldry::Arms> ArmsOf(std::string_view a_key);

        // DHR-20: the earned parts, the soul handler fed an event, and Your Story's line held back while testing
        heraldry::Earned EarnedNow();
        void             SetEarned(const heraldry::Earned& a_earned);
        void             FeedSouls(float a_souls);
        void             QuietStory(bool a_quiet);
        // DHR-20, thanes: the game's record read ("" when it reads), the holds it names, and the check as a load runs it
        std::string                     ReadThaneRecord(std::vector<heraldry::Hold>& a_thane);
        void                            CheckThanes();
        // DHR-20, guild offices: the offices the game says the player holds, and the check as a load runs it
        std::vector<heraldry::Grant>    ReadOffices();
        void                            CheckOffices();
        // DHR-20, sibling deeds: what DovahStable and DovahWorks say, as one line
        std::string                     ReadDeeds();

        // DHR-47: the INI's bSelfTest set back to 0, in the file and in the settings, so a run happens once
        void SelfTestFlagOff();

        // the co-save records written, read back into fresh stores and written again: "" when every one matches,
        // else what didn't; a_summary gets what was compared
        std::string RoundTrip(std::string& a_summary);
    }
}

// DHUB-215: exported from DovahHub.dll by Feature.cpp
extern "C" __declspec(dllexport) const void* DovahHeraldry_RequestApi(std::uint32_t a_version);
