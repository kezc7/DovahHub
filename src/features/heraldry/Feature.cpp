#include "pch.h"
#include "Plugin.h"

#include "Feature.h"

#include "GameThread.h"
#include "Herald.h"
#include "HeraldParts.h"
#include "SelfTest.h"

#include <atomic>

namespace dovah::Herald::Feature
{
    namespace
    {
        std::atomic<bool> g_decided{ false };
        std::atomic<bool> g_on{ false };
        std::atomic<bool> g_attempted{ false };
        std::atomic<bool> g_started{ false };
        std::atomic<void (*)()> g_armsChanged{ nullptr };
        std::atomic<void (*)(const std::string&)> g_textureReady{ nullptr };  // DHUB-217

        constexpr RE::FormID kForgeGlobal = 0x813;  // DovahHeraldry_Enabled (GLOB)
    }

    void Decide(bool a_on)
    {
        g_on = a_on;
        g_decided = true;
    }

    bool Decided() noexcept { return g_decided.load(); }
    bool On() noexcept { return g_on.load(); }

    void Start(const std::filesystem::path& a_ini)
    {
        if (!On() || g_attempted.exchange(true)) return;
        detail::SetIniPath(a_ini);
        Herald::Install();
        SelfTest::Install();  // DHR-47
        g_started = true;
    }

    bool Started() noexcept { return g_started.load(); }

    void OnPostLoadGame(bool a_loaded)
    {
        if (!Started()) return;
        // DHR-118: kPostLoadGame's data says whether the load worked; after a failed load there's no save to look at
        if (!a_loaded) {
            logger::warn("the save didn't load; nothing looked at until one does");
            return;
        }
        Herald::OnGameLoaded();
        SelfTest::OnGameLoaded();  // DHR-47: the flag's run waits for a save loaded, never a new game (Helgen's opening)
    }

    void OnNewGame()
    {
        if (!Started()) return;
        Herald::OnGameLoaded();
    }

    void OnArmsChanged(void (*a_callback)()) { g_armsChanged = a_callback; }

    void ArmsChanged()
    {
        if (auto* callback = g_armsChanged.load()) callback();
    }

    void OnTextureReady(void (*a_callback)(const std::string&)) { g_textureReady = a_callback; }

    void TextureReady(const std::string& a_json)
    {
        if (auto* callback = g_textureReady.load()) callback(a_json);
    }

    void FamilyChanged()
    {
        if (!Started()) return;
        GameThread::Defer("reading the family", [] { detail::ReadFamily(); });
    }

    void SetForgeGlobal(bool a_on)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* global = data ? data->LookupForm<RE::TESGlobal>(kForgeGlobal, "DovahHeraldry.esp") : nullptr;
        if (!global) {
            static bool said = false;
            if (!said) logger::warn("DovahHub: Heraldry: DovahHeraldry.esp's DovahHeraldry_Enabled isn't loaded; the forge's Heraldry recipes follow the plugin, not the switch");
            said = true;
            return;
        }
        global->value = a_on ? 1.0f : 0.0f;
    }
}

// DovahHeraldry_API.h. DHUB-215: from DovahHub.dll, and nothing while Heraldry is off this session, so another mod sees
// "DovahHeraldry not installed", as it did without DovahHeraldry.dll.
extern "C" __declspec(dllexport) const void* DovahHeraldry_RequestApi(std::uint32_t a_version)
{
    if (dovah::Herald::Feature::Decided() && !dovah::Herald::Feature::On()) return nullptr;
    return dovah::Herald::detail::RequestApi(a_version);
}
