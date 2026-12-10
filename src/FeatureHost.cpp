#include "pch.h"
#include "FeatureHost.h"

#include "CosaveFile.h"
#include "GameThread.h"
#include "Mcm.h"
#include "NativeText.h"
#include "PageFolders.h"
#include "features/damage/Api.h"
#include "features/damage/Feature.h"
#include "features/damage/FightLog.h"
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

        std::mutex g_lock;
        Features::Switches g_atStart;
        Features::Running g_running;
        std::atomic<bool> g_read{ false };
        bool g_oldDllTold = false;
        std::filesystem::path g_damageIni;
        std::filesystem::path g_menuIni;
        bool g_oldMenuDllTold = false;

        // A save from before the merge: its DovahDamage chunk, read at kPreLoadGame and taken by the load.
        struct Pending
        {
            std::string save;
            std::vector<CosaveFile::Chunk> chunks;
        };
        std::mutex g_pendingLock;
        Pending g_pending;
        bool g_sawDamageRecord = false;  // this load's 'WYFR' had a HIST record: it wins over the old chunk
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
            {
                const std::lock_guard lock{ g_pendingLock };
                pending = std::move(g_pending);
                g_pending = {};
                saw = g_sawDamageRecord;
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
        for (const auto& key : bad) logger::warn("DovahHub: DovahHub.ini {} is not true or false; using true", key);
        const bool oldDamage = ::GetModuleHandleW(L"DovahDamage.dll") != nullptr;
        const bool oldMenu = ::GetModuleHandleW(L"DovahMenu.dll") != nullptr;
        {
            const std::lock_guard lock{ g_lock };
            g_atStart = switches;
            g_running = Features::Decide(switches, oldDamage, oldMenu);
        }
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
        StartMenu();
        if (!g_running.damage) {
            logger::info("DovahHub: Damage is off this session: no hooks, no tab and no API; its saved fight history still loads and saves");
            return;
        }
        dovah::feature::Start({ g_damageIni, g_running.damageNumbers });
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
        Pending pending;
        {
            const std::lock_guard lock{ g_pendingLock };
            pending.save = std::exchange(g_preLoadSave, std::string());
        }
        if (!pending.save.empty()) {
            const auto path = CosaveFile::SavePath(GameFolder(), LocalSavePath(), pending.save);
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
        TellOldDll();
    }

    void OnPostLoadGame()
    {
        // A save whose co-save has nothing of DovahHub's: SKSE called no load callback, so the old chunk is read now.
        // Engine-dependent: SKSE's ResolveFormID still knows this save's plugin list after its load.
        TakePending(SKSE::GetSerializationInterface(), "after the load");
        dovah::feature::OnPostLoadGame();
        DovahMenu::Feature::OnPostLoadGame();
        TellOldDll();
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        dovah::fights::SaveRecord(a_intfc);
    }

    bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length)
    {
        if (a_type != dovah::fights::kRecord) return false;
        SkseSource source(a_intfc);
        dovah::fights::LoadRecord(a_version, a_length, source);
        const std::lock_guard lock{ g_pendingLock };
        g_sawDamageRecord = true;
        return true;
    }

    void FinishLoad(SKSE::SerializationInterface* a_intfc)
    {
        TakePending(a_intfc, "during the load");
    }

    void Revert()
    {
        dovah::fights::Revert();
        const std::lock_guard lock{ g_pendingLock };
        g_sawDamageRecord = false;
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
                                   { "running", { { "damage", running.damage }, { "damageNumbers", running.damageNumbers }, { "menu", running.menu } } },
                                   { "note", std::string(Features::NoteKey(Features::RestartNote(a_chosen, running))) },
                                   { "menuNote", std::string(Features::NoteKey(Features::MenuNote(a_chosen, running))) } };
        return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}
