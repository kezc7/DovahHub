#include "pch.h"
#include "FeatureHost.h"

#include "Boundary.h"
#include "CosaveFile.h"
#include "GameThread.h"
#include "Mcm.h"
#include "ModuleHost.h"
#include "NativeText.h"
#include "PageFolders.h"
#include "features/damage/Api.h"
#include "features/damage/Feature.h"
#include "features/damage/FightLog.h"
#include "features/heraldry/Feature.h"
#include "features/heraldry/Herald.h"
#include "features/keepsakes/Feature.h"
#include "features/menu/Feature.h"
#include "host/MagelightShared.h"
#include "third_party/nlohmann/json.hpp"

#include <atomic>
#include <fstream>
#include <mutex>
#include <vector>

namespace DovahHub::FeatureHost
{
    namespace
    {
        constexpr std::uint32_t kOldDamageId = 'DDMG';  // DovahDamage's own co-save ID, before the merge
        constexpr std::uint32_t kOldHeraldryId = 'DHER';  // DHUB-215: DovahHeraldry's
        constexpr std::uint32_t kOldKeepsakesId = 'DKSK';  // DHUB-217: DovahHub Keepsakes'

        std::mutex g_lock;
        Features::Switches g_atStart;
        Features::Running g_running;
        std::atomic<bool> g_read{ false };
        bool g_oldDllTold = false;
        std::filesystem::path g_damageIni;
        std::filesystem::path g_menuIni;
        bool g_oldMenuDllTold = false;
        std::filesystem::path g_heraldryIni;
        bool g_oldHeraldryDllTold = false;
        std::filesystem::path g_keepsakesIni;
        bool g_oldKeepsakesDllTold = false;

        // A save from before the merge: its DovahDamage and DovahHeraldry chunks, read at kPreLoadGame and taken by the
        // load.
        struct Pending
        {
            std::string save;
            std::vector<CosaveFile::Chunk> chunks;
            std::vector<CosaveFile::Chunk> heraldry;  // DHUB-215: DHER's records
            std::vector<CosaveFile::Chunk> keepsakes;  // DHUB-217: DKSK's records
        };
        std::mutex g_pendingLock;
        Pending g_pending;
        bool g_sawDamageRecord = false;  // this load's 'WYFR' had a HIST record: it wins over the old chunk
        bool g_sawHeraldryRecord = false;  // DHUB-215: and a record of Heraldry's: they win over DHER's
        bool g_sawKeepsakesRecord = false;  // DHUB-217: and a record of Keepsakes': they win over DKSK's
        std::string g_preLoadSave;       // kPreLoadGame's save name

        std::filesystem::path GameFolder()
        {
            // SKSE's log folder is <My Games>\<game>\SKSE; SKSE keeps the co-saves under <My Games>\<game> too
            const auto logs = SKSE::log::log_directory();
            return logs ? logs->parent_path() : std::filesystem::path{};
        }

        std::string LocalSavePath()
        {
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = ini->GetSetting("sLocalSavePath:General")) {
                    if (const char* text = setting->GetString(); text && *text) return text;
                }
            }
            return "Saves\\";
        }

        // SKSE's interface during a load, for the feature's record
        struct SkseSource final : dovah::fights::RecordSource
        {
            SKSE::SerializationInterface* intfc;
            explicit SkseSource(SKSE::SerializationInterface* a_intfc) : intfc(a_intfc) {}
            std::uint32_t Read(void* a_buffer, std::uint32_t a_length) override { return intfc->ReadRecordData(a_buffer, a_length); }
            bool Resolve(std::uint32_t a_old, std::uint32_t& a_new) override
            {
                RE::FormID resolved = 0;
                if (!intfc->ResolveFormID(a_old, resolved)) return false;
                a_new = resolved;
                return true;
            }
        };

        // the old chunk's bytes; FormIDs go through SKSE's ResolveFormID for this save, so a changed load order is
        // handled as a normal load handles it
        struct ChunkSource final : dovah::fights::RecordSource
        {
            CosaveFile::Reader reader;
            const SKSE::SerializationInterface* intfc;
            ChunkSource(std::string_view a_bytes, const SKSE::SerializationInterface* a_intfc) : reader{ a_bytes }, intfc(a_intfc) {}
            std::uint32_t Read(void* a_buffer, std::uint32_t a_length) override { return reader.Read(a_buffer, a_length); }
            bool Resolve(std::uint32_t a_old, std::uint32_t& a_new) override
            {
                RE::FormID resolved = 0;
                if (!intfc || !intfc->ResolveFormID(a_old, resolved)) return false;
                a_new = resolved;
                return true;
            }
        };

        // the old chunk, when this load's 'WYFR' had no record of its own
        void TakePending(const SKSE::SerializationInterface* a_intfc, const char* a_when)
        {
            Pending pending;
            bool saw = false;
            bool sawHeraldry = false;
            bool sawKeepsakes = false;
            {
                const std::lock_guard lock{ g_pendingLock };
                pending = std::move(g_pending);
                g_pending = {};
                saw = g_sawDamageRecord;
                sawHeraldry = g_sawHeraldryRecord;
                sawKeepsakes = g_sawKeepsakesRecord;
            }
            // DHUB-217: Keepsakes' records, through the same reads a load under DovahHub uses
            if (!pending.keepsakes.empty()) {
                if (sawKeepsakes) {
                    logger::info("DovahHub: Keepsakes: save {} has its keepsakes under DovahHub; its older DovahHub Keepsakes copy was left unread", pending.save);
                } else {
                    for (const auto& chunk : pending.keepsakes) {
                        if (!keepsakes::feature::OwnsRecord(chunk.type)) continue;
                        keepsakes::feature::LoadRecord(chunk.type, chunk.version, std::vector<std::uint8_t>(chunk.bytes.begin(), chunk.bytes.end()));
                    }
                    keepsakes::feature::FinishLoad(a_intfc);
                    logger::info("DovahHub: Keepsakes: save {} is from before the merge; its DovahHub Keepsakes records were read from the save's own "
                                 "co-save ({}), and are saved under DovahHub from the next save",
                                 pending.save, a_when);
                }
            }
            // DHUB-215: Heraldry's records, through the same LoadRecord a load under DovahHub uses
            if (!pending.heraldry.empty()) {
                if (sawHeraldry) {
                    logger::info("DovahHub: Heraldry: save {} has its arms under DovahHub; its older DovahHeraldry copy was left unread", pending.save);
                } else {
                    for (const auto& chunk : pending.heraldry) {
                        if (!dovah::Herald::OwnsRecord(chunk.type)) continue;
                        const std::vector<std::uint8_t> bytes(chunk.bytes.begin(), chunk.bytes.end());
                        dovah::Herald::LoadRecord(chunk.type, chunk.version, bytes, a_intfc);
                    }
                    const bool loaded = dovah::Herald::LoadedAny();
                    dovah::Herald::FinishLoad();
                    logger::info("DovahHub: Heraldry: save {} is from before the merge; its DovahHeraldry records were {} from the save's own "
                                 "co-save ({}), and are saved under DovahHub from the next save",
                                 pending.save, loaded ? "read" : "not read", a_when);
                }
            }
            if (pending.chunks.empty()) return;
            if (saw) {
                logger::info("DovahHub: Damage: save {} has its fight history under DovahHub; its older DovahDamage copy was left unread",
                             pending.save);
                return;
            }
            int loaded = 0;
            for (const auto& chunk : pending.chunks) {
                if (chunk.type != dovah::fights::kRecord) continue;
                ChunkSource source(chunk.bytes, a_intfc);
                if (dovah::fights::LoadRecord(chunk.version, static_cast<std::uint32_t>(chunk.bytes.size()), source)) ++loaded;
            }
            logger::info("DovahHub: Damage: save {} is from before the merge; its DovahDamage fight history was {} from the save's own "
                         "co-save ({}), and is saved under DovahHub from the next save",
                         pending.save, loaded ? "read" : "not read", a_when);
        }

        // shown once a session, once a save is up: the HUD isn't there at data load
        void ShowOldDllBox(const char* a_phrase, const char* a_what)
        {
            DovahHub::GameThread::Defer([a_phrase, a_what]() {
                const char* ok = "OK";
                if (auto* settings = RE::GameSettingCollection::GetSingleton()) {
                    if (auto* setting = settings->GetSetting("sOk")) {
                        if (const char* text = setting->GetString(); text && text[0] != '\0') ok = text;
                    }
                }
                RE::BSString message(DovahHub::NativeText::Phrase(a_phrase).c_str());
                RE::BSTArray<RE::BSString> buttons;
                buttons.push_back(RE::BSString(ok));
                const RE::BSTSmartPointer<RE::IMessageBoxCallback> callback;
                const bool created = RE::MessageBoxMenu::Create(message, callback, 0, 4, 10, buttons);
                logger::info("DovahHub: {}: the old DLL's notice shown in game ({})", a_what, created ? "ok" : "not created");
            });
        }

        void TellOldDll()
        {
            if (!g_oldDllTold && g_running.oldDamageDll) {
                g_oldDllTold = true;
                ShowOldDllBox("DovahDamage is now part of DovahHub. Untick the old DovahDamage mod in your mod manager.", "Damage");
            }
            if (!g_oldMenuDllTold && g_running.oldMenuDll) {
                g_oldMenuDllTold = true;
                ShowOldDllBox("DovahMenu is now part of DovahHub. Untick the old DovahMenu mod in your mod manager.", "Mod menus");
            }
            if (!g_oldHeraldryDllTold && g_running.oldHeraldryDll) {
                g_oldHeraldryDllTold = true;
                ShowOldDllBox("DovahHeraldry is now part of DovahHub. Untick the old DovahHeraldry mod in your mod manager, and keep DovahHeraldry.esp ticked.", "Heraldry");
            }
            // DHUB-217: only when Keepsakes was turned on here: while it's off (the default) the old mod is how the
            // player has Keepsakes, and is left to run
            if (!g_oldKeepsakesDllTold && g_running.oldKeepsakesDll && g_atStart.keepsakes) {
                g_oldKeepsakesDllTold = true;
                ShowOldDllBox("DovahHub Keepsakes is now part of DovahHub. Untick the old DovahHub Keepsakes mod in your mod manager, and keep DovahHubKeepsakes.esp ticked.",
                              "Keepsakes");
            }
        }

        // DHUB-215: DovahHub's pictures of arms (the Family page and its gallery), when someone's arms change
        void RefreshArms()
        {
            DovahHub::Boundary::Run("a Heraldry change", []() {  // DHUB-191, as main.cpp's listener for the old DLL
                DovahHub::Core::RunScript("window.dovahhubRefreshArms && window.dovahhubRefreshArms(); window.dovahhubFamilyGalleryRefresh && window.dovahhubFamilyGalleryRefresh();");
            });
        }

        // DovahHeraldry.esp's recipes show while arms are drawn: by Heraldry here, or by the old DovahHeraldry.dll while
        // that is still installed (it keeps the feature off here)
        void SetForge()
        {
            DovahHub::GameThread::Run([]() {
                const auto running = Running();
                dovah::Herald::Feature::SetForgeGlobal(running.heraldry || running.oldHeraldryDll);
            });
        }

        // DHUB-214: the list reads the Mods tab's MCM names for its rows' "Settings"
        void MenuNamesChanged() { DovahMenu::Feature::McmNamesChanged(); }
    }

    void OnPostLoad()
    {
        std::string text;
        {
            std::ifstream file(DovahHub::PageFolders::GetSettingsPath(), std::ios::binary);
            if (file) text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        std::vector<std::string> bad;
        const auto switches = Features::Read(text, &bad);
        for (const auto& key : bad) logger::warn("DovahHub: DovahHub.ini {} is not true or false; using its default", key);
        const bool oldDamage = ::GetModuleHandleW(L"DovahDamage.dll") != nullptr;
        const bool oldMenu = ::GetModuleHandleW(L"DovahMenu.dll") != nullptr;
        const bool oldHeraldry = ::GetModuleHandleW(L"DovahHeraldry.dll") != nullptr;
        const bool oldKeepsakes = ::GetModuleHandleW(L"DovahHubKeepsakes.dll") != nullptr;
        {
            const std::lock_guard lock{ g_lock };
            g_atStart = switches;
            g_running = Features::Decide(switches, oldDamage, oldMenu, oldHeraldry, oldKeepsakes);
        }
        // DHUB-220: from here DovahDamage_RequestApi answers for Damage, or nullptr while it is off; its calls answer
        // NotReady until Damage starts at kDataLoaded
        dovah::api::SetServing(g_running.damage);
        // DHUB-217: from here DovahHubKeepsakes_RequestApi answers for Keepsakes, or nullptr while it is off
        keepsakes::feature::Decide(g_running.keepsakes);
        // DHUB-215: from here DovahHeraldry_RequestApi answers for Heraldry, or nullptr while it is off
        dovah::Herald::Feature::Decide(g_running.heraldry);
        // DHUB-214: from here DovahMenu_RequestApi answers for the list, or nullptr while it is off (Magelight is
        // checked at kDataLoaded, and turns it off then)
        DovahMenu::Feature::Decide(g_running.menu);
        g_read = true;
        logger::info("DovahHub: features this session: Damage {} (DovahHub.ini [Features] Damage={}), damage numbers {} (DamageNumbers={})",
                     g_running.damage ? "on" : (oldDamage ? "off: the old DovahDamage.dll is still installed" : "off"), switches.damage,
                     g_running.damageNumbers ? "shown" : "off", switches.damageNumbers);
        logger::info("DovahHub: features this session: the list of mod menus {} (DovahHub.ini [Features] ModMenus={})",
                     g_running.menu ? "on, if DovahHub is on Magelight UI" : (oldMenu ? "off: the old DovahMenu.dll is still installed" : "off"),
                     switches.menu);
        if (oldMenu) {
            // both would hook the same input call and answer the same API
            logger::warn("DovahHub: DovahMenu is now part of DovahHub, and DovahMenu.dll is still loaded: the list stays off this session. "
                         "Untick the old DovahMenu mod in your mod manager.");
        }
        logger::info("DovahHub: features this session: Heraldry {} (DovahHub.ini [Features] Heraldry={})",
                     g_running.heraldry ? "on" : (oldHeraldry ? "off: the old DovahHeraldry.dll is still installed" : "off"), switches.heraldry);
        if (oldHeraldry) {
            // both would hook the same activator and draw over the same textures
            logger::warn("DovahHub: DovahHeraldry is now part of DovahHub, and DovahHeraldry.dll is still loaded: Heraldry stays off this session. "
                         "Untick the old DovahHeraldry mod in your mod manager, and keep DovahHeraldry.esp ticked.");
        }
        logger::info("DovahHub: features this session: Keepsakes {} (DovahHub.ini [Features] Keepsakes={}){}",
                     g_running.keepsakes ? "on" : (oldKeepsakes && switches.keepsakes ? "off: the old DovahHubKeepsakes.dll is still installed" : "off"),
                     switches.keepsakes, oldKeepsakes && !switches.keepsakes ? "; the old DovahHubKeepsakes.dll is installed and runs Keepsakes on its own" : "");
        if (oldKeepsakes && switches.keepsakes) {
            // both would hook the same book menu and place the same things
            logger::warn("DovahHub: DovahHub Keepsakes is now part of DovahHub, and DovahHubKeepsakes.dll is still loaded: Keepsakes stays off this session. "
                         "Untick the old DovahHub Keepsakes mod in your mod manager, and keep DovahHubKeepsakes.esp ticked.");
        }
        if (oldDamage) {
            // both would hook the same places: every hit counted twice and two overlays
            logger::warn("DovahHub: DovahDamage is now part of DovahHub, and DovahDamage.dll is still loaded: Damage stays off this session. "
                         "Untick the old DovahDamage mod in your mod manager.");
        }

        // DovahHub-Damage.ini beside DovahHub.ini, from DovahDamage's own file once (MERGE-DESIGN section 5). Done
        // whether or not Damage runs, so the file is there for the page and for the next start.
        g_damageIni = DovahHub::PageFolders::GetDovahHubModuleDirectory() / "DovahHub-Damage.ini";
        const auto old = std::filesystem::current_path() / "Data" / "SKSE" / "Plugins" / "DovahDamage.ini";
        std::string detail;
        switch (Features::PrepareIni(g_damageIni, old, dovah::feature::DefaultIni(), detail)) {
        case Features::IniStep::Kept: break;
        case Features::IniStep::Copied:
            logger::info("DovahHub: Damage: settings copied from {} to {} (the old file is left as it was)", old.string(), g_damageIni.string());
            break;
        case Features::IniStep::Default:
            if (detail.empty()) logger::info("DovahHub: Damage: no DovahDamage.ini to copy; default settings written to {}", g_damageIni.string());
            else logger::warn("DovahHub: Damage: {} could not be copied ({}); default settings written to {}", old.string(), detail, g_damageIni.string());
            break;
        case Features::IniStep::Failed:
            logger::error("DovahHub: Damage: {} could not be written ({}); Damage uses its defaults", g_damageIni.string(), detail);
            break;
        }

        // DHUB-215: DovahHub-Heraldry.ini beside DovahHub.ini, from DovahHeraldry's own file once. Without one, Heraldry
        // starts with its defaults and writes the file when a setting is changed, as DovahHeraldry did.
        g_heraldryIni = DovahHub::PageFolders::GetDovahHubModuleDirectory() / "DovahHub-Heraldry.ini";
        {
            const auto oldHeraldryIni = std::filesystem::current_path() / "Data" / "SKSE" / "Plugins" / "DovahHeraldry.ini";
            std::error_code heraldryError;
            if (!std::filesystem::exists(g_heraldryIni, heraldryError) && std::filesystem::is_regular_file(oldHeraldryIni, heraldryError)) {
                std::string heraldryDetail;
                switch (Features::PrepareIni(g_heraldryIni, oldHeraldryIni, "", heraldryDetail)) {
                case Features::IniStep::Copied:
                    logger::info("DovahHub: Heraldry: settings copied from {} to {} (the old file is left as it was)", oldHeraldryIni.string(), g_heraldryIni.string());
                    break;
                case Features::IniStep::Kept: break;
                default:
                    logger::warn("DovahHub: Heraldry: {} could not be copied ({}); Heraldry starts with its defaults", oldHeraldryIni.string(), heraldryDetail);
                    break;
                }
            }
        }

        // DHUB-217: DovahHub-Keepsakes.ini beside DovahHub.ini, from DovahHub Keepsakes' own file once. Without one, Keepsakes
        // writes its defaults there when it starts (LoadSettings), as DovahHub Keepsakes did.
        g_keepsakesIni = DovahHub::PageFolders::GetDovahHubModuleDirectory() / "DovahHub-Keepsakes.ini";
        {
            const auto oldKeepsakesIni = std::filesystem::current_path() / "Data" / "SKSE" / "Plugins" / "DovahHubKeepsakes.ini";
            std::error_code keepsakesError;
            if (!std::filesystem::exists(g_keepsakesIni, keepsakesError) && std::filesystem::is_regular_file(oldKeepsakesIni, keepsakesError)) {
                std::string keepsakesDetail;
                switch (Features::PrepareIni(g_keepsakesIni, oldKeepsakesIni, "", keepsakesDetail)) {
                case Features::IniStep::Copied:
                    logger::info("DovahHub: Keepsakes: settings copied from {} to {} (the old file is left as it was)", oldKeepsakesIni.string(), g_keepsakesIni.string());
                    break;
                case Features::IniStep::Kept: break;
                default:
                    logger::warn("DovahHub: Keepsakes: {} could not be copied ({}); Keepsakes starts with its defaults", oldKeepsakesIni.string(), keepsakesDetail);
                    break;
                }
            }
        }
        // its co-save records, on or off (data), and its settings while it runs
        keepsakes::feature::Register(g_keepsakesIni);

        // DHUB-214: DovahHub-Menu.ini beside DovahHub.ini, from DovahMenu's own file once. Without one, the list writes
        // its own defaults when it starts (Settings::Load), so nothing is written here.
        g_menuIni = DovahHub::PageFolders::GetDovahHubModuleDirectory() / "DovahHub-Menu.ini";
        const auto oldMenuIni = std::filesystem::current_path() / "Data" / "SKSE" / "Plugins" / "DovahMenu.ini";
        std::error_code error;
        if (!std::filesystem::exists(g_menuIni, error) && std::filesystem::is_regular_file(oldMenuIni, error)) {
            std::string menuDetail;
            switch (Features::PrepareIni(g_menuIni, oldMenuIni, "", menuDetail)) {
            case Features::IniStep::Copied:
                logger::info("DovahHub: Mod menus: settings copied from {} to {} (the old file is left as it was)", oldMenuIni.string(), g_menuIni.string());
                break;
            case Features::IniStep::Kept: break;
            default:
                // an empty file: the list writes its defaults into it
                logger::warn("DovahHub: Mod menus: {} could not be copied ({}); the list starts with its defaults", oldMenuIni.string(), menuDetail);
                break;
            }
        }
    }

    void OnDataLoaded()
    {
        // DHUB-233: each feature starts inside its own boundary, so one that throws (a folder name the system code page
        // can't spell, say) is logged and leaves the others starting as they would
        DovahHub::Boundary::Run("starting Mod menus", []() { StartMenu(); });
        DovahHub::Boundary::Run("starting Heraldry", []() { StartHeraldry(); });
        DovahHub::Boundary::Run("starting Keepsakes", []() { StartKeepsakes(); });
        if (!g_running.damage) {
            logger::info("DovahHub: Damage is off this session: no hooks, no tab and no API; its saved fight history still loads and saves");
            return;
        }
        DovahHub::Boundary::Run("starting Damage", []() { dovah::feature::Start({ g_damageIni, g_running.damageNumbers }); });
    }

    void StartHeraldry()
    {
        // DovahHub's pictures of arms hear the feature in-process; with the old DLL, main.cpp listens to it instead
        dovah::Herald::Feature::OnArmsChanged(&RefreshArms);
        if (!Running().heraldry) {
            logger::info("DovahHub: Heraldry is off this session: no hooks, no tab and no API; its saved arms and banners still load and save, "
                         "and the forge hides its recipes");
            return;
        }
        dovah::Herald::Feature::Start(g_heraldryIni);
    }

    void StartKeepsakes()
    {
        // Keepsakes' plaques hear Heraldry's finished textures in-process (its listener on "DovahHeraldry" hears only the
        // old DLL's)
        dovah::Herald::Feature::OnTextureReady(&keepsakes::feature::HeraldryTextureReady);
        if (!Running().keepsakes) {
            logger::info("DovahHub: Keepsakes is off this session: no hooks, no tab and no API; its saved keepsakes still load and save");
            return;
        }
        keepsakes::feature::Start();
    }

    void StartMenu()
    {
        if (!Running().menu) {
            logger::info("DovahHub: the list of mod menus is off this session: no input hook, no key, no view; DovahMenu_RequestApi answers nullptr");
            return;
        }
        // The list is a view of DovahHub's own Magelight mod: without Magelight UI (PrismaUI only) it stays off
        if (!DovahHub::MagelightShared::Api() || !DovahHub::MagelightShared::Mod()) {
            {
                const std::lock_guard lock{ g_lock };
                Features::NoMagelight(g_running);
            }
            DovahMenu::Feature::Decide(false);
            logger::info("DovahHub: the list of mod menus needs Magelight UI 1.5 or later; it is off this session");
            return;
        }
        DovahHub::Mcm::OnMcmNamesChanged(&MenuNamesChanged);
        DovahMenu::Feature::Host host;
        host.mcmNames = []() { return DovahHub::Mcm::McmNames(); };
        host.readMcmNames = []() { DovahHub::Mcm::ReadMcmNames(); };
        host.openModSettings = [](const std::string& a_name) { return DovahHub::Mcm::OpenModSettings(a_name); };
        DovahMenu::Feature::Start(g_menuIni, std::move(host));
    }

    void NotePreLoadSave(const void* a_data, std::uint32_t a_length)
    {
        const auto* name = static_cast<const char*>(a_data);
        const std::lock_guard lock{ g_pendingLock };
        g_preLoadSave = name && a_length ? std::string(name, strnlen(name, a_length)) : std::string();
    }

    void OnPreLoadGame()
    {
        DovahMenu::Feature::OnPreLoadGame();
        dovah::feature::OnPreLoadGame();
        keepsakes::feature::OnPreLoadGame();  // DHUB-217: its records are forgotten, on or off
        Pending pending;
        {
            const std::lock_guard lock{ g_pendingLock };
            pending.save = std::exchange(g_preLoadSave, std::string());
        }
        if (!pending.save.empty()) {
            const auto path = CosaveFile::SavePath(GameFolder(), LocalSavePath(), pending.save);
            // DHUB-217: DovahHub Keepsakes' chunk, unless the old DovahHubKeepsakes.dll is still installed: it reads and
            // writes its own then, and a copy here would go stale
            if (!Running().oldKeepsakesDll) {
                const auto keepsakesChunk = CosaveFile::ReadFile(path, kOldKeepsakesId);
                switch (keepsakesChunk.status) {
                case CosaveFile::Status::Found:
                    pending.keepsakes = keepsakesChunk.chunks;
                    logger::info("DovahHub: Keepsakes: save {} has a DovahHub Keepsakes chunk from before the merge ({} records); kept for the load",
                                 pending.save, pending.keepsakes.size());
                    break;
                case CosaveFile::Status::Malformed:
                    logger::warn("DovahHub: Keepsakes: the co-save {} couldn't be read ({}); keepsakes from before the merge aren't brought in",
                                 path.string(), keepsakesChunk.why);
                    break;
                default: break;
                }
            }
            // DHUB-215: DovahHeraldry's chunk too. DHUB-233: unless the old DovahHeraldry.dll is still installed, as for
            // Keepsakes above: it keeps that chunk itself then, and DovahHub writes no records of its own (Save)
            const auto heraldry = Running().oldHeraldryDll ? CosaveFile::Result{} : CosaveFile::ReadFile(path, kOldHeraldryId);
            switch (heraldry.status) {
            case CosaveFile::Status::Found:
                pending.heraldry = heraldry.chunks;
                logger::info("DovahHub: Heraldry: save {} has a DovahHeraldry chunk from before the merge ({} records); kept for the load",
                             pending.save, pending.heraldry.size());
                break;
            case CosaveFile::Status::Malformed:
                logger::warn("DovahHub: Heraldry: the co-save {} couldn't be read ({}); arms from before the merge aren't brought in",
                             path.string(), heraldry.why);
                break;
            default: break;
            }
            const auto read = CosaveFile::ReadFile(path, kOldDamageId);
            switch (read.status) {
            case CosaveFile::Status::Found:
                pending.chunks = read.chunks;
                logger::info("DovahHub: Damage: save {} has a DovahDamage chunk from before the merge ({} records); kept for the load",
                             pending.save, pending.chunks.size());
                break;
            case CosaveFile::Status::Absent: break;
            case CosaveFile::Status::Missing:
                logger::info("DovahHub: Damage: no co-save at {} to look for DovahDamage's records in", path.string());
                break;
            case CosaveFile::Status::Malformed:
                logger::warn("DovahHub: Damage: the co-save {} couldn't be read ({}); a fight history from before the merge isn't brought in",
                             path.string(), read.why);
                break;
            }
        }
        const std::lock_guard lock{ g_pendingLock };
        g_pending = std::move(pending);
    }

    void OnNewGame()
    {
        {
            const std::lock_guard lock{ g_pendingLock };
            g_pending = {};
        }
        dovah::feature::OnNewGame();
        DovahMenu::Feature::OnNewGame();
        SetForge();
        dovah::Herald::Feature::OnNewGame();
        keepsakes::feature::OnNewGame();
        TellOldDll();
    }

    void OnPostLoadGame(bool a_loaded)
    {
        // A save whose co-save has nothing of DovahHub's: SKSE called no load callback, so the old chunk is read now.
        // Engine-dependent: SKSE's ResolveFormID still knows this save's plugin list after its load.
        TakePending(SKSE::GetSerializationInterface(), "after the load");
        dovah::feature::OnPostLoadGame();
        DovahMenu::Feature::OnPostLoadGame();
        SetForge();
        dovah::Herald::Feature::OnPostLoadGame(a_loaded);
        keepsakes::feature::OnPostLoadGame(a_loaded);  // DHUB-217: after its old chunk was read, above
        TellOldDll();
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        // DHUB-233: not while the old DLL is installed. It keeps its own record in its own chunk then, and a copy here
        // would be read first on a later load and hide whatever the old DLL recorded meanwhile (as Keepsakes, below).
        const auto running = Running();
        if (!running.oldDamageDll) dovah::fights::SaveRecord(a_intfc);
        if (!running.oldHeraldryDll) dovah::Herald::OnSave(a_intfc);  // DHUB-215: on or off
        keepsakes::feature::Save(a_intfc);  // DHUB-217: while it runs, or when this save brought Keepsakes records
    }

    bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length)
    {
        if (dovah::Herald::OwnsRecord(a_type)) {
            dovah::Herald::LoadRecord(a_intfc, a_type, a_version, a_length);
            const std::lock_guard lock{ g_pendingLock };
            g_sawHeraldryRecord = true;
            return true;
        }
        if (keepsakes::feature::OwnsRecord(a_type)) {
            // DHUB-217: Keepsakes' own size check is in its read
            std::vector<std::uint8_t> bytes(a_length);
            if (a_length && a_intfc->ReadRecordData(bytes.data(), a_length) != a_length) {
                logger::error("DovahHub: Keepsakes: a record of {} bytes was cut short", a_length);
                return true;
            }
            keepsakes::feature::LoadRecord(a_type, a_version, bytes);
            const std::lock_guard lock{ g_pendingLock };
            g_sawKeepsakesRecord = true;
            return true;
        }
        if (a_type != dovah::fights::kRecord) return false;
        SkseSource source(a_intfc);
        dovah::fights::LoadRecord(a_version, a_length, source);
        const std::lock_guard lock{ g_pendingLock };
        g_sawDamageRecord = true;
        return true;
    }

    void FinishLoad(SKSE::SerializationInterface* a_intfc)
    {
        dovah::Herald::FinishLoad();  // DHUB-215: the records read above, applied together
        keepsakes::feature::FinishLoad(a_intfc);  // DHUB-217: and Keepsakes' placed things matched to this load order
        TakePending(a_intfc, "during the load");
    }

    void Revert()
    {
        dovah::fights::Revert();
        dovah::Herald::Revert(dovah::Herald::Feature::Started());  // DHUB-215: the world part only while it runs
        keepsakes::feature::Revert();  // DHUB-217: its listeners (the world part) are there only while it runs
        const std::lock_guard lock{ g_pendingLock };
        g_sawDamageRecord = false;
        g_sawHeraldryRecord = false;
        g_sawKeepsakesRecord = false;
    }

    Features::Running Running()
    {
        const std::lock_guard lock{ g_lock };
        return g_running;
    }

    bool DamageRunning()
    {
        return g_read.load() && Running().damage;
    }

    const DOVAHDAMAGE_API::DovahDamageApi2* DamageApi2()
    {
        if (DamageRunning()) return static_cast<const DOVAHDAMAGE_API::DovahDamageApi2*>(dovah::api::Request(DOVAHDAMAGE_API::kApiVersion2));
        // the old DovahDamage.dll, while it's what's installed (DovahDamage_API.h looks there first)
        return DOVAHDAMAGE_API::RequestApi2();
    }

    std::string PageJson(const Features::Switches& a_chosen)
    {
        const auto running = Running();
        const nlohmann::json json{ { "damage", a_chosen.damage },
                                   { "damageNumbers", a_chosen.damageNumbers },
                                   { "menu", a_chosen.menu },
                                   { "heraldry", a_chosen.heraldry },
                                   { "running", { { "damage", running.damage }, { "damageNumbers", running.damageNumbers }, { "menu", running.menu },
                                                  { "heraldry", running.heraldry } } },
                                   { "heraldryNote", std::string(Features::NoteKey(Features::HeraldryNote(a_chosen, running))) },
                                   { "note", std::string(Features::NoteKey(Features::RestartNote(a_chosen, running))) },
                                   { "menuNote", std::string(Features::NoteKey(Features::MenuNote(a_chosen, running))) } };
        return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}
