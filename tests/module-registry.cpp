// The module registry behind DovahHub_API.h: register, duplicate, unregister, short descs,
// settings and page directories. Built with /DDOVAHHUB_MODULE_TEST and src/ModuleRegistry.cpp.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "ModuleRegistry.h"
#include "third_party/nlohmann/json.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <string>
#include <thread>

using DovahHub::Modules::Registry;
using DOVAHHUB_API::ModuleDesc;
using DOVAHHUB_API::Result;

namespace
{
    int g_requests = 0;
    const char* OnRequest(const char*, const char*, void*)
    {
        ++g_requests;
        return "{}";
    }
    void OnEvent(const char*, void*) {}

    ModuleDesc Stable()
    {
        ModuleDesc desc{};
        desc.size = sizeof(desc);
        desc.id = "stable";
        desc.tab = "Stables";
        desc.group = "Character";
        desc.pageDir = "modules\\stable";
        desc.version = "0.3.0";
        desc.onRequest = &OnRequest;
        desc.onEvent = &OnEvent;
        desc.user = &g_requests;
        return desc;
    }
}

int main()
{
    Registry registry;
    DOVAHHUB_API::ModuleId stable = 0;

    // Register: everything copied, the page folder cleaned.
    {
        std::string id = "stable";
        auto desc = Stable();
        desc.id = id.c_str();
        CHECK(registry.Register(&desc, &stable) == Result::Ok && stable != 0);
        id = "changed";  // the registry kept its own copy
        const auto module = registry.Get(stable);
        CHECK(module && module->id == "stable" && module->tab == "Stables" && module->version == "0.3.0");
        CHECK(module->pageDir == "modules/stable/");
        CHECK(module->onEvent == &OnEvent && module->user == &g_requests);
        CHECK(registry.Find("STABLE") && registry.Find("STABLE")->handle == stable);
    }

    // Duplicates, any case, keep the first.
    {
        auto desc = Stable();
        desc.id = "Stable";
        desc.tab = "Other";
        DOVAHHUB_API::ModuleId again = 99;
        CHECK(registry.Register(&desc, &again) == Result::Duplicate && again == 0);
        CHECK(registry.Get(stable)->tab == "Stables" && registry.List().size() == 1);
    }

    // Bad descs.
    {
        CHECK(registry.Register(nullptr, nullptr) == Result::InvalidArgument);
        auto desc = Stable();
        desc.id = "pets";
        desc.onRequest = nullptr;
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // onRequest is required
        desc = Stable();
        desc.id = "pets!";
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // not a slug
        desc.id = "a-very-long-module-id-over-32-chars";
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        desc = Stable();
        desc.id = "pets";
        desc.pageDir = nullptr;
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // a tab needs its page
        for (const char* dir : { "../outside/", "/rooted/", "C:/drive/", "modules/./x/", "modules//x/", "mod ules/" }) {
            desc.pageDir = dir;
            CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        }
        desc.pageDir = "modules/pets/";
        desc.tab = "   ";
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // a tab with no title
        CHECK(registry.List().size() == 1);
    }

    // size smaller than sizeof: must cover onRequest; onEvent and user are read only when covered.
    {
        auto desc = Stable();
        desc.id = "damage";
        desc.tab = nullptr;  // settings-only
        desc.pageDir = nullptr;
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, onRequest));
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, onEvent));
        DOVAHHUB_API::ModuleId damage = 0;
        CHECK(registry.Register(&desc, &damage) == Result::Ok);
        const auto module = registry.Get(damage);
        CHECK(module && module->tab.empty() && module->pageDir.empty() && !module->onEvent && !module->user);
        desc.size = 0;
        desc.id = "zero";
        CHECK(registry.Register(&desc, nullptr) == Result::InvalidArgument);
    }

    // DovahMenu row: asked for, read only when covered; page-only modules always get it.
    {
        auto desc = Stable();
        desc.menuRow = true;
        desc.id = "rowed";
        DOVAHHUB_API::ModuleId rowed = 0, older = 0, page = 0, own = 0;
        CHECK(registry.Register(&desc, &rowed) == Result::Ok && registry.Get(rowed)->menuRow);
        desc.id = "older";
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, menuRow));
        CHECK(registry.Register(&desc, &older) == Result::Ok && !registry.Get(older)->menuRow);
        desc.size = sizeof(desc);
        desc.menuRow = false;
        desc.id = "own";
        CHECK(registry.Register(&desc, &own) == Result::Ok && !registry.Get(own)->menuRow);
        desc.id = "pageonly";
        CHECK(registry.Register(&desc, &page, true) == Result::Ok && registry.Get(page)->menuRow);
        for (const auto handle : { rowed, older, own, page }) {
            CHECK(registry.Unregister(handle) == Result::Ok);
        }
    }

    // The group is ignored, whatever it says.
    {
        auto desc = Stable();
        desc.id = "works";
        desc.group = "Suite";
        CHECK(registry.Register(&desc, nullptr) == Result::Ok);
        desc.id = "chronicle";
        desc.group = nullptr;
        CHECK(registry.Register(&desc, nullptr) == Result::Ok);
    }

    // Settings: JSON with a settings array, bounded.
    {
        const auto before = registry.Generation();
        CHECK(registry.SetSettings(stable, R"({"title":"Stables","settings":[{"key":"names","type":"toggle","value":true}]})") == Result::Ok);
        CHECK(registry.Generation() > before);
        CHECK(registry.Get(stable)->settings.find("\"names\"") != std::string::npos);
        CHECK(registry.SetSettings(stable, "not json") == Result::InvalidArgument);
        CHECK(registry.SetSettings(stable, R"({"settings":{}})") == Result::InvalidArgument);
        CHECK(registry.SetSettings(stable, std::string(DovahHub::Modules::kMaxSettingsBytes + 1, ' ')) == Result::InvalidArgument);
        CHECK(registry.SetSettings(12345, R"({"settings":[]})") == Result::InvalidModule);
    }

    // Unregister: gone, the id free again, the handle never reused.
    {
        CHECK(registry.Unregister(stable) == Result::Ok);
        CHECK(!registry.Get(stable) && !registry.Find("stable"));
        CHECK(registry.Unregister(stable) == Result::InvalidModule);
        CHECK(registry.Unregister(0) == Result::InvalidModule);
        auto desc = Stable();
        DOVAHHUB_API::ModuleId again = 0;
        CHECK(registry.Register(&desc, &again) == Result::Ok && again != stable);
    }

    // Registration order is kept, for the order of tabs in a group.
    {
        const auto list = registry.List();
        CHECK(list.size() == 4 && list[0].id == "damage" && list[1].id == "works" && list[2].id == "chronicle" && list[3].id == "stable");
    }

    // PushJson: dropped before the view exists, checked, and turned into the page's call.
    {
        const auto module = registry.Find("stable")->handle;
        std::string script = "left over";
        CHECK(registry.PreparePush(module, R"({"renamed":{"name":"Frost"}})", false, script) == Result::NotReady && script.empty());
        CHECK(registry.PreparePush(module, nullptr, true, script) == Result::InvalidArgument);
        CHECK(registry.PreparePush(module, "{bad", true, script) == Result::InvalidArgument);
        CHECK(registry.PreparePush(4242, "{}", true, script) == Result::InvalidModule);
        const std::string big(DovahHub::Modules::kMaxPushBytes + 1, ' ');
        CHECK(registry.PreparePush(module, big.c_str(), true, script) == Result::InvalidArgument);
        CHECK(registry.PreparePush(module, R"( {"renamed":{"name":"Frost</script>"}} )", true, script) == Result::Ok);
        CHECK(script == R"(window.dovahhubModulePush && window.dovahhubModulePush("stable",{"renamed":{"name":"Frost</script>"}});)");
    }

    // AddSection: the three tabs only, a title at most 64 bytes, an empty title removes the block.
    {
        const auto module = registry.Find("stable")->handle;
        const auto before = registry.Generation();
        CHECK(registry.SetSection(module, "companions", "Horse") == Result::Ok);
        CHECK(registry.SetSection(module, "bestiary", "Hunted from the saddle") == Result::Ok);
        CHECK(registry.Generation() > before);
        CHECK(registry.Get(module)->sections.size() == 2 && registry.Get(module)->sections.at("companions") == "Horse");
        CHECK(registry.SetSection(module, "companions", "Mount") == Result::Ok && registry.Get(module)->sections.at("companions") == "Mount");
        CHECK(registry.SetSection(module, "map", "Horse") == Result::InvalidArgument);
        // A module asks for a tab this DovahHub doesn't have and gets InvalidArgument: DovahHeraldry keeps its own
        // Family view when "family" is refused, so an unknown tab must never come back Ok.
        CHECK(registry.SetSection(module, "families", "Arms") == Result::InvalidArgument && registry.SetSection(module, "Family", "Arms") == Result::InvalidArgument &&
              registry.SetSection(module, "", "Arms") == Result::InvalidArgument && !registry.Get(module)->sections.contains("families"));
        CHECK(registry.SetSection(module, "people", "Letters") == Result::Ok && registry.SetSection(module, "people", "") == Result::Ok);  // 0.97.0
        CHECK(registry.SetSection(module, "family", "Coat of arms") == Result::Ok && registry.SetSection(module, "family", "") == Result::Ok);  // the family gallery hook
        // DHUB-103: "now", the phone's Now page; "Now" and "nowadays" stay refused.
        CHECK(registry.SetSection(module, "now", "Horses") == Result::Ok && registry.Get(module)->sections.at("now") == "Horses" && registry.SetSection(module, "now", "") == Result::Ok);
        CHECK(registry.SetSection(module, "Now", "Horses") == Result::InvalidArgument && registry.SetSection(module, "nowadays", "Horses") == Result::InvalidArgument);
        CHECK(registry.SetSection(module, "ledger", "Horses") == Result::Ok && registry.SetSection(module, "ledger", "") == Result::Ok);  // DHUB-107: Assets
        CHECK(registry.SetSection(module, "character", std::string(65, 'x')) == Result::InvalidArgument);
        CHECK(registry.SetSection(4242, "character", "Horse") == Result::InvalidModule);
        CHECK(registry.SetSection(module, "bestiary", "") == Result::Ok && !registry.Get(module)->sections.contains("bestiary"));
    }

    // SetSettingStatus: only a "status" setting's key; kept with the module; gone when the schema drops it.
    {
        const auto module = registry.Find("stable")->handle;
        CHECK(registry.SetSettings(module, R"({"settings":[{"key":"names","type":"toggle"},{"key":"stabled","type":"status","value":"..."}]})") == Result::Ok);
        const auto before = registry.Generation();
        std::string id;
        CHECK(registry.SetStatus(module, "stabled", "3 horses\nstabled", &id) == Result::Ok && id == "stable");
        CHECK(registry.Get(module)->statuses.at("stabled") == "3 horses stabled");
        CHECK(registry.Generation() == before);
        CHECK(registry.SetStatus(module, "names", "on") == Result::NotFound);
        CHECK(registry.SetStatus(module, "missing", "x") == Result::NotFound);
        CHECK(registry.SetStatus(4242, "stabled", "x") == Result::InvalidModule);
        CHECK(registry.SetStatus(module, "stabled", std::string(300, 'y')) == Result::Ok && registry.Get(module)->statuses.at("stabled").size() == DovahHub::Modules::kMaxStatusLength);
        CHECK(registry.SetSettings(module, R"({"settings":[{"key":"names","type":"toggle"}]})") == Result::Ok);
        CHECK(registry.Get(module)->statuses.empty());
    }

    // DHUB-102: what a module lets a phone ask: reads, actions (some to confirm), refused otherwise.
    {
        using DovahHub::Modules::JudgeRemote;
        using DovahHub::Modules::ParseRemote;
        using DovahHub::Modules::RemoteVerdict;
        const auto module = registry.Find("stable")->handle;
        CHECK(registry.Get(module)->remote.reads.empty() && JudgeRemote(registry.Get(module)->remote, "call") == RemoteVerdict::Refused);
        CHECK(JudgeRemote(registry.Get(module)->remote, "settings") == RemoteVerdict::Read);  // the page's own settings read, always
        CHECK(registry.SetRemote(module, R"({"reads":["status","horses"],"actions":[{"request":"call","title":"Call horse"},
            {"request":"release","title":"Release Frost","confirm":true,"confirmText":"Frost goes free.","payload":{"horse":"frost"}},
            {"request":"rename","title":"Rename","quick":false}]})") == Result::Ok);
        const auto remote = registry.Get(module)->remote;
        CHECK(JudgeRemote(remote, "status") == RemoteVerdict::Read && JudgeRemote(remote, "call") == RemoteVerdict::Action);
        CHECK(JudgeRemote(remote, "setting") == RemoteVerdict::Refused && JudgeRemote(remote, "action") == RemoteVerdict::Refused && JudgeRemote(remote, "sectionAction") == RemoteVerdict::Refused);
        CHECK(remote.actions[1].confirm && remote.actions[1].payload == R"({"horse":"frost"})" && !remote.actions[2].quick && remote.actions[0].quick);
        for (const auto* bad : { "[]", "{", R"({"reads":["setting"]})", R"({"reads":["a b"]})", R"({"actions":[{"request":"x"}]})", R"({"actions":[{"request":"x","title":"T","payload":[]}]})",
                                 R"({"actions":[{"request":"","title":"T"}]})" }) {
            CHECK(!ParseRemote(bad) && registry.SetRemote(module, bad) == Result::InvalidArgument);
        }
        CHECK(registry.Get(module)->remote.actions.size() == 3);  // a bad call changes nothing
        CHECK(registry.SetRemote(4242, "{}") == Result::InvalidModule);
        CHECK(registry.SetRemote(module, "{}") == Result::Ok && JudgeRemote(registry.Get(module)->remote, "call") == RemoteVerdict::Refused);
    }

    // DHUB-97: map layers, a slug each, a title, eight at most; an empty title removes one.
    {
        const auto module = registry.Find("stable")->handle;
        const auto before = registry.Generation();
        CHECK(registry.SetMapLayer(module, "horses", "Horses") == Result::Ok && registry.Get(module)->mapLayers.at("horses") == "Horses" && registry.Generation() > before);
        CHECK(registry.SetMapLayer(module, "Horses!", "x") == Result::InvalidArgument && registry.SetMapLayer(module, "horses", std::string(65, 'x')) == Result::InvalidArgument);
        CHECK(registry.SetMapLayer(4242, "horses", "Horses") == Result::InvalidModule);
        for (int i = 0; i < 7; ++i) CHECK(registry.SetMapLayer(module, "l" + std::to_string(i), "L") == Result::Ok);
        CHECK(registry.SetMapLayer(module, "ninth", "Too many") == Result::InvalidArgument && registry.SetMapLayer(module, "horses", "Stables") == Result::Ok);
        CHECK(registry.SetMapLayer(module, "horses", "") == Result::Ok && !registry.Get(module)->mapLayers.contains("horses"));
    }

    // DHUB-110: the Family page's gallery. "familyGallery" is a tab; near misses stay refused, so DovahHeraldry's
    // fallback (keeping its gallery on the Herald tab) can't break silently. A fake provider's replies, cleaned.
    {
        const auto module = registry.Find("stable")->handle;
        CHECK(registry.SetSection(module, "familyGallery", "Arms of others") == Result::Ok && registry.Get(module)->sections.at("familyGallery") == "Arms of others");
        CHECK(registry.SetSection(module, "familygallery", "x") == Result::InvalidArgument && registry.SetSection(module, "FamilyGallery", "x") == Result::InvalidArgument &&
              registry.SetSection(module, "gallery", "x") == Result::InvalidArgument && registry.SetSection(module, "familyGallery ", "x") == Result::InvalidArgument);
        CHECK(registry.SetSection(module, "familyGallery", "") == Result::Ok && !registry.Get(module)->sections.contains("familyGallery"));

        using DovahHub::Modules::CleanGallery;
        using DovahHub::Modules::IsArmsKey;
        CHECK(IsArmsKey("player") && IsArmsKey("Skyrim.esm|0xA2C94") && IsArmsKey("My Mod.esp|0x1"));
        CHECK(!IsArmsKey("") && !IsArmsKey("Player") && !IsArmsKey("Skyrim.esm|0xa2c94") && !IsArmsKey("Skyrim.esm|000A2C94") && !IsArmsKey("|0x1") &&
              !IsArmsKey("Skyrim.esm|0x") && !IsArmsKey("Skyrim.esm|0x123456789") && !IsArmsKey("a|b|0x1") && !IsArmsKey("1234"));
        CHECK(!CleanGallery("{}") && !CleanGallery("not json") && !CleanGallery("") && CleanGallery("[]") == std::string("[]"));  // nothing to show
        const auto cleaned = nlohmann::json::parse(*CleanGallery(R"([
            {"key":"player","name":"Ysolde","caption":"Me","blazon":"Azure, a dragon displayed Or","action":"edit","actionLabel":"Edit their arms"},
            {"key":"Skyrim.esm|0xA2C94","name":"Lydia","action":"edit"},
            {"key":"Skyrim.esm|0xA2C94","name":"Lydia again"},
            {"key":"Skyrim.esm|0x1A694","name":""},
            {"key":"Skyrim.esm|1A694","name":"Bad key"},
            {"key":"Skyrim.esm|0x1A695","name":"Bad action","action":"Edit!","actionLabel":"Edit"},
            "not a shield", 42])"));
        CHECK(cleaned.size() == 3 && cleaned[0]["key"] == "player" && cleaned[0]["action"] == "edit" && cleaned[0]["actionLabel"] == "Edit their arms");
        CHECK(cleaned[1]["name"] == "Lydia" && !cleaned[1].contains("action") && cleaned[1]["caption"] == "");  // an action without its label: no button
        CHECK(cleaned[2]["key"] == "Skyrim.esm|0x1A695" && !cleaned[2].contains("action"));                     // a bad slug: no button
        nlohmann::json many = nlohmann::json::array();
        for (int i = 1; i <= 60; ++i) many.push_back({ { "key", "Skyrim.esm|0x" + std::to_string(i) }, { "name", std::string(100, 'n') }, { "blazon", std::string(300, 'b') } });
        const auto capped = nlohmann::json::parse(*CleanGallery(many.dump()));
        CHECK(capped.size() == DovahHub::Modules::kMaxGalleryShields && capped[0]["name"].get<std::string>().size() == 80 && capped[0]["blazon"].get<std::string>().size() == 200);
        // Cut on a character, never inside one: 79 ASCII and then a two-byte letter stays at 79 bytes.
        const auto cut = nlohmann::json::parse(*CleanGallery(R"([{"key":"player","name":")" + std::string(79, 'a') + "\xC3\xA9" + R"("}])"));
        CHECK(cut[0]["name"].get<std::string>().size() == 79);
    }
    std::cout << "PASS family gallery: \"familyGallery\" taken and near misses refused; shields cleaned (key forms, names, actions with labels, 40 at most, cut on a character)\n";

    // DHUB-159: a call into a module holds it; Unregister off the game thread waits for that call to end.
    {
        Registry calls;
        auto desc = Stable();
        DovahHub::Modules::ModuleId id = 0;
        CHECK(calls.Register(&desc, &id) == Result::Ok);
        CHECK(!Registry::Call(calls, 0) && !Registry::Call(calls, id + 99));  // nothing registered there
        std::atomic<bool> inside{ false };
        std::thread worker([&]() {
            const Registry::Call call{ calls, id };
            CHECK(call && calls.Running(id) == 1);
            inside = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        });
        while (!inside) std::this_thread::yield();
        const auto start = std::chrono::steady_clock::now();
        bool timedOut = true;
        CHECK(calls.Unregister(id, std::chrono::milliseconds(2000), &timedOut) == Result::Ok);
        const auto waited = std::chrono::steady_clock::now() - start;
        worker.join();
        CHECK(!timedOut && waited >= std::chrono::milliseconds(100) && calls.Running(id) == 0);
        CHECK(!Registry::Call(calls, id));  // gone: no new call starts
        // On the game thread (no wait) it returns at once, even with a call running on this same stack.
        CHECK(calls.Register(&desc, &id) == Result::Ok);
        {
            const Registry::Call call{ calls, id };
            CHECK(call && calls.Unregister(id) == Result::Ok);
        }
        CHECK(calls.Running(id) == 0);
        // A call still running when the wait is up: Unregister returns and says so.
        CHECK(calls.Register(&desc, &id) == Result::Ok);
        std::atomic<bool> held{ false }, release{ false };
        std::thread slow([&]() {
            const Registry::Call call{ calls, id };
            held = true;
            while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        });
        while (!held) std::this_thread::yield();
        CHECK(calls.Unregister(id, std::chrono::milliseconds(50), &timedOut) == Result::Ok && timedOut);
        release = true;
        slow.join();
        CHECK(calls.Running(id) == 0);
    }
    std::cout << "PASS module calls: a call holds its module; Unregister waits for it off the game thread, not on it, and says when it gave up\n";

    // DHUB-240: API 1.1. A desc is API 1.0 until the module sets apiMinor = kApiMinor (copying the header changes nothing
    // on its own: DovahStable builds the capture's path itself); an older desc
    // (80 bytes on x64, ending at menuRow and its padding) never reaches it, whatever its padding holds.
    {
        static_assert(DOVAHHUB_API::kApiMinor == 1);
        static_assert(sizeof(void*) != 8 || offsetof(ModuleDesc, menuRow) == 72, "the 0.99.47 desc's last field");
        static_assert(sizeof(void*) != 8 || offsetof(ModuleDesc, apiMinor) == 80, "apiMinor starts after the older desc's padding");
        static_assert(offsetof(ModuleDesc, apiMinor) >= offsetof(ModuleDesc, menuRow) + sizeof(bool));
        // A 4-byte field would sit at 76, inside the older desc's 80 bytes, where its padding is.
        static_assert(sizeof(void*) != 8 || (offsetof(ModuleDesc, menuRow) + sizeof(bool) + 3) / 4 * 4 + 4 <= offsetof(ModuleDesc, apiMinor));
        static_assert(sizeof(ModuleDesc) == offsetof(ModuleDesc, apiMinor) + sizeof(std::uint64_t), "apiMinor is the last field");
        const std::size_t olderSize = offsetof(ModuleDesc, apiMinor);  // sizeof(ModuleDesc) in 0.99.47's header
        Registry api;
        DOVAHHUB_API::ModuleId id = 0;
        const auto in = [&](DOVAHHUB_API::ModuleId a_id, const char* a_name) {
            const auto module = api.Get(a_id);
            return module && DovahHub::Modules::CapturesInPictures(a_name, &*module);
        };
        auto fresh = Stable();
        CHECK(fresh.apiMinor == 0);
        CHECK(api.Register(&fresh, &id) == Result::Ok && api.Get(id)->apiMinor == 0 && !in(id, "stable"));
        auto asks = Stable();
        asks.id = "wheel";
        asks.apiMinor = DOVAHHUB_API::kApiMinor;
        CHECK(api.Register(&asks, &id) == Result::Ok && api.Get(id)->apiMinor == 1 && in(id, "wheel"));
        // An older module: its size stops before apiMinor; the bytes after it (here a 1, as padding might hold) aren't read.
        auto older = Stable();
        older.id = "pets";
        older.size = static_cast<std::uint32_t>(olderSize);
        older.apiMinor = 1;
        CHECK(api.Register(&older, &id) == Result::Ok && api.Get(id)->apiMinor == 0);
        CHECK(!in(id, "pets"));
        // A module.json without "apiMinor" (ModuleHost sets 0), and one asking for 1.1.
        auto page = Stable();
        page.id = "works";
        page.apiMinor = 0;
        CHECK(api.Register(&page, &id, true) == Result::Ok && !in(id, "works"));
        page.id = "dfc";
        page.apiMinor = 1;
        CHECK(api.Register(&page, &id, true) == Result::Ok && in(id, "dfc"));
        // DovahHub's own self-test captures, which no registered module stands behind.
        CHECK(DovahHub::Modules::CapturesInPictures("dovahhub", nullptr) && !DovahHub::Modules::CapturesInPictures("stable", nullptr));
    }
    std::cout << "PASS module API 1.1: a module asks for it, a new desc left alone and an older desc's padding stay 1.0, module.json opts in\n";

    // Callbacks are only ever called by the caller, with copies.
    CHECK(g_requests == 0);
    std::cout << "PASS module registry: register, duplicate, short descs, groups, settings, sections, statuses, unregister, order\n";
    return 0;
}
