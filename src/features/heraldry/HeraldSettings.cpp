#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "GameThread.h"
#include "HomeBanners.h"
#include "StandingBanners.h"
#include "Textures.h"
#include "core/Localization.h"

namespace dovah::Herald::detail
{
    // ---- settings: DovahHeraldry.ini, shown in DovahHub's Settings tab ------------------------------------------------

    Settings                     g_settings;
    std::atomic<heraldry::Finish> g_apiFinish = Settings{}.finish;

    // DHUB-215: DovahHub-Heraldry.ini beside DovahHub.ini (src/FeatureHost.cpp copies DovahHeraldry.ini there once)
    namespace
    {
        std::filesystem::path g_iniPath = std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHub-Heraldry.ini";
    }
    void                  SetIniPath(const std::filesystem::path& a_path) { g_iniPath = a_path; }
    std::filesystem::path IniPath() { return g_iniPath; }

    void LoadSettings()
    {
        std::ifstream file(IniPath(), std::ios::binary);
        if (!file) return;  // first run: the defaults ("follow")
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        g_settings = Settings::FromIni(text);
        g_apiFinish = g_settings.finish;
        Textures::SetWorn(g_settings.finish == heraldry::Finish::Weathered);  // DHR-101
        logger::info("settings: language {} (showing {})", g_settings.language, g_settings.Effective());
    }

    // what shows the settings' words in DovahHub: the Settings tab and the Character section's title
    void ShowSettings()
    {
        if (!g_hub || !g_module) return;
        g_hub->AddSettings(g_module, SettingsSchema(g_settings).c_str());
        if (DOVAHHUB_API::Has095(g_hub)) g_hub->AddSection(g_module, "character", std::string(Translate("Arms", g_settings.Effective())).c_str());
        // DHR-23: the family's arms on DovahHub's own Family page (0.98.7); an older DovahHub keeps them on the Herald tab
        if (DOVAHHUB_API::Has095(g_hub) && g_hub->hostVersionNumber >= DOVAHHUB_API::kHostWithFamilySection) {
            const bool was = g_familyOnHub;
            g_familyOnHub = g_hub->AddSection(g_module, "family", std::string(Translate("Arms", g_settings.Effective())).c_str()) == DOVAHHUB_API::Result::Ok;
            if (g_familyOnHub != was) logger::info("family: {}", g_familyOnHub ? "the family's arms are on DovahHub's Family page" : "DovahHub refused its Family page section; the Herald tab keeps the family");
        }
        // DHR-53: the gallery of everyone else's arms on DovahHub's Family page too (0.99.0); an older DovahHub refuses
        // "familyGallery" and the Herald tab keeps the gallery
        if (DOVAHHUB_API::Has095(g_hub) && g_hub->hostVersionNumber >= DOVAHHUB_API::kHostWithFamilyGallery) {
            const bool was = g_galleryOnHub;
            g_galleryOnHub = g_hub->AddSection(g_module, "familyGallery", std::string(Translate("Everyone's arms", g_settings.Effective())).c_str()) == DOVAHHUB_API::Result::Ok;
            if (g_galleryOnHub != was) logger::info("family: {}", g_galleryOnHub ? "the gallery of everyone else's arms is on DovahHub's Family page" : "DovahHub refused its Family page gallery; the Herald tab keeps the gallery");
        }
    }

    // under MO2 the file lands in Overwrite, so updates never replace it
    // DHR-37: the ESP's item names in the chosen language (the ESP itself has them in English). Only this plugin's
    // base forms change. Game thread: the names live on the forms. DHR-49: the standing banner's "Take down" prompt (the
    // activator's text override) follows too, through StandingBanners' hook.
    constexpr std::pair<RE::FormID, std::string_view> kItemNames[] = {
        { 0x801, "Standing Banner" }, { 0x811, "Standing Banner" },
        { 0x812, "Banner" },  // DHR-107: a home's movable wall banner
        // DHUB-216: these four were inside the comment above, so they kept the plugin's English names in every language
        { 0x802, "Standing Banner (packed)" }, { 0x804, "Heraldic Shield" }, { 0x808, "Heraldic Cape" }, { 0x80B, "Heraldic Barding" },
        { 0x80D, "Heraldic Tabard" },  // DHR-23
    };

    void NameItemsIn(std::string_view a_language)
    {
        GameThread::Note("naming the items");
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) return;
        const std::string language(a_language);
        int               named = 0;
        for (const auto& [id, english] : kItemNames) {
            auto* form = data->LookupForm(id, "DovahHeraldry.esp");
            if (auto* name = form ? form->As<RE::TESFullName>() : nullptr) {
                name->fullName = std::string(Translate(english, language)).c_str();
                ++named;
            }
        }
        logger::info("names: {} items named in {}", named, language);
        StandingBanners::SetLanguage(language);
    }

    void NameItems() { NameItemsIn(g_settings.Effective()); }

    void SaveSettings(const Settings& a_settings)
    {
        g_settings = a_settings;
        g_apiFinish = g_settings.finish;
        Textures::SetWorn(g_settings.finish == heraldry::Finish::Weathered);  // DHR-101
        std::error_code ec;
        std::filesystem::create_directories(IniPath().parent_path(), ec);
        std::ofstream file(IniPath(), std::ios::binary | std::ios::trunc);
        if (!file || !(file << g_settings.ToIni())) logger::warn("settings: could not write {}", PathText(IniPath()));
        ShowSettings();
        RefreshTexture();         // the finish is in the texture too
        for (const auto& key : g_texActors) RefreshFollower(key);
        HomeBanners::Refresh();   // Banners in my homes, on or off, for the home the player stands in
        GameThread::Run("naming the items", [] { NameItems(); });  // the language may have changed
    }

    std::span<const std::pair<RE::FormID, std::string_view>> ItemNames() { return kItemNames; }
}

namespace dovah::Herald
{
    using namespace detail;

    Settings CurrentSettings() { return g_settings; }
    std::filesystem::path SettingsPath() { return IniPath(); }
}
