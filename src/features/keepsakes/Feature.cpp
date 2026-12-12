#include "pch.h"
#include "Plugin.h"

#include "Feature.h"

#include "Bounties.h"
#include "Commands.h"
#include "Frames.h"
#include "GameThread.h"
#include "Hub.h"
#include "Letters.h"
#include "Notice.h"
#include "Placement.h"
#include "PosterWalls.h"
#include "Posters.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Textures.h"
#include "Trophies.h"
#include "api/DovahHubKeepsakes_API.h"

// the other features' exports, in this DLL
extern "C" __declspec(dllexport) const void* DovahHeraldry_RequestApi(std::uint32_t a_version);
extern "C" __declspec(dllexport) const void* DovahDamage_RequestApi(std::uint32_t a_version);

namespace keepsakes::feature
{
    namespace
    {
        std::atomic<bool> g_decided{ false };
        std::atomic<bool> g_on{ false };
        std::atomic<bool> g_attempted{ false };
        std::atomic<bool> g_started{ false };

        bool IsFeatureOn(const char* a_feature)
        {
            if (!a_feature) return false;
            const std::string_view f(a_feature);
            const auto             s = hub::Current();
            if (f == "posters") return s.posters;
            if (f == "trophies") return s.trophies;
            if (f == "letters") return s.letters;
            return false;
        }
    }

    const std::string g_versionString = std::format("{}.{}.{}", DOVAH_KEEPSAKES_VERSION_MAJOR, DOVAH_KEEPSAKES_VERSION_MINOR, DOVAH_KEEPSAKES_VERSION_PATCH);

    const DOVAHKEEPSAKES_API::DovahKeepsakesApi1 g_api1{
        DOVAHKEEPSAKES_API::kApiVersion1,
        g_versionString.c_str(),
        DOVAHKEEPSAKES_API::PackVersion(DOVAH_KEEPSAKES_VERSION_MAJOR, DOVAH_KEEPSAKES_VERSION_MINOR, DOVAH_KEEPSAKES_VERSION_PATCH),
        &IsFeatureOn,
    };

    void Decide(bool a_on)
    {
        g_on = a_on;
        g_decided = true;
    }

    bool Decided() noexcept { return g_decided.load(); }
    bool On() noexcept { return g_on.load(); }

    void LoadSettings(const std::filesystem::path& a_ini)
    {
        if (On()) {
            hub::SetIniPath(a_ini);
            hub::LoadSettings();
        }
    }

    void Register()
    {
        saves::Install();
        bounties::Register();
        posters::Register();
        posterwalls::Register();
        trophies::Register();
        letters::Register();
        walls::Register();
        placement::Register();
    }

    void Start()
    {
        if (!On() || g_attempted.exchange(true)) return;
        // kPostLoad's pump: DovahHub's own (GameThread.cpp)
        gamethread::Install();
        textures::Init();
        placement::Install();
        bounties::Install();
        posters::Install();
        posterwalls::Install();
        reading::Install();
        trophies::Install();
        letters::Install();
        walls::Install();  // DKS-62 to DKS-64
        notice::Install();
        commands::Install();
        if (records::Check()) records::ApplyNames(hub::Current().Effective());
        hub::Install();
        selftest::Install();  // after the module is registered: DovahHub's runner takes our module id
        g_started = true;
    }

    bool Started() noexcept { return g_started.load(); }

    // every playthrough starts from nothing of the last one (SAVE-LEAK): forgotten before a load and on a new game, and
    // "loaded" runs even for a save with no Keepsakes data
    void OnPreLoadGame()
    {
        gamethread::Forget();
        hub::ForgetSave();
        saves::BeforeLoad();
    }

    void OnPostLoadGame(bool a_loaded)
    {
        saves::AfterLoad(a_loaded);
        if (!a_loaded || !Started()) return;
        logger::info("Keepsakes: game ready (save loaded)");
        gamethread::AtLoad();
    }

    void OnNewGame()
    {
        if (Started()) logger::info("Keepsakes: game ready (new game)");
        gamethread::Forget();
        hub::ForgetSave();
        saves::NewGame();
        if (Started()) gamethread::AtLoad();
    }

    bool OwnsRecord(std::uint32_t a_type) { return saves::Owns(a_type); }
    void Save(SKSE::SerializationInterface* a_intfc) { saves::Save(a_intfc); }
    void LoadRecord(std::uint32_t a_type, std::uint32_t a_version, const std::vector<std::uint8_t>& a_bytes) { saves::ReadRecord(a_type, a_version, a_bytes); }
    void FinishLoad(const SKSE::SerializationInterface* a_intfc) { saves::FinishLoad(a_intfc); }
    void Revert() { saves::Revert(); }

    void StoryEvent(const std::string& a_json)
    {
        if (Started()) letters::StoryEvent(a_json);
    }

    void HeraldryTextureReady(const std::string& a_json)
    {
        if (Started()) trophies::HeraldryTextureReady(a_json);
    }

    const DOVAHHERALDRY_API::DovahHeraldryApi1* HeraldryApi()
    {
        if (const auto* api = DovahHeraldry_RequestApi(DOVAHHERALDRY_API::kApiVersion1)) return static_cast<const DOVAHHERALDRY_API::DovahHeraldryApi1*>(api);
        return DOVAHHERALDRY_API::RequestApi();  // the old DovahHeraldry.dll
    }

    const DOVAHDAMAGE_API::DovahDamageApi1* DamageApi()
    {
        if (const auto* api = DovahDamage_RequestApi(DOVAHDAMAGE_API::kApiVersion1)) return static_cast<const DOVAHDAMAGE_API::DovahDamageApi1*>(api);
        return DOVAHDAMAGE_API::RequestApi();  // the old DovahDamage.dll
    }
}

// DovahHubKeepsakes_API.h. DHUB-217: from DovahHub.dll, and nothing while Keepsakes is off this session, so another mod
// sees "Keepsakes not installed", as it did without DovahHubKeepsakes.dll.
extern "C" __declspec(dllexport) const void* DovahHubKeepsakes_RequestApi(std::uint32_t a_version)
{
    if (!keepsakes::feature::Decided() || !keepsakes::feature::On()) return nullptr;
    return a_version == DOVAHKEEPSAKES_API::kApiVersion1 ? &keepsakes::feature::g_api1 : nullptr;
}
