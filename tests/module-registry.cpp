// The module registry behind DovahHub_API.h: register, duplicate, unregister, short descs,
// settings and page directories. Built with /DDOVAHHUB_MODULE_TEST and src/ModuleRegistry.cpp.
#include "ModuleRegistry.h"

#include <cassert>
#include <cstddef>
#include <iostream>
#include <string>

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
        assert(registry.Register(&desc, &stable) == Result::Ok && stable != 0);
        id = "changed";  // the registry kept its own copy
        const auto module = registry.Get(stable);
        assert(module && module->id == "stable" && module->tab == "Stables" && module->version == "0.3.0");
        assert(module->pageDir == "modules/stable/");
        assert(module->onEvent == &OnEvent && module->user == &g_requests);
        assert(registry.Find("STABLE") && registry.Find("STABLE")->handle == stable);
    }

    // Duplicates, any case, keep the first.
    {
        auto desc = Stable();
        desc.id = "Stable";
        desc.tab = "Other";
        DOVAHHUB_API::ModuleId again = 99;
        assert(registry.Register(&desc, &again) == Result::Duplicate && again == 0);
        assert(registry.Get(stable)->tab == "Stables" && registry.List().size() == 1);
    }

    // Bad descs.
    {
        assert(registry.Register(nullptr, nullptr) == Result::InvalidArgument);
        auto desc = Stable();
        desc.id = "pets";
        desc.onRequest = nullptr;
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // onRequest is required
        desc = Stable();
        desc.id = "pets!";
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // not a slug
        desc.id = "a-very-long-module-id-over-32-chars";
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        desc = Stable();
        desc.id = "pets";
        desc.pageDir = nullptr;
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // a tab needs its page
        for (const char* dir : { "../outside/", "/rooted/", "C:/drive/", "modules/./x/", "modules//x/", "mod ules/" }) {
            desc.pageDir = dir;
            assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        }
        desc.pageDir = "modules/pets/";
        desc.tab = "   ";
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);  // a tab with no title
        assert(registry.List().size() == 1);
    }

    // size smaller than sizeof: must cover onRequest; onEvent and user are read only when covered.
    {
        auto desc = Stable();
        desc.id = "damage";
        desc.tab = nullptr;  // settings-only
        desc.pageDir = nullptr;
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, onRequest));
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, onEvent));
        DOVAHHUB_API::ModuleId damage = 0;
        assert(registry.Register(&desc, &damage) == Result::Ok);
        const auto module = registry.Get(damage);
        assert(module && module->tab.empty() && module->pageDir.empty() && !module->onEvent && !module->user);
        desc.size = 0;
        desc.id = "zero";
        assert(registry.Register(&desc, nullptr) == Result::InvalidArgument);
    }

    // DovahMenu row: asked for, read only when covered; page-only modules always get it.
    {
        auto desc = Stable();
        desc.menuRow = true;
        desc.id = "rowed";
        DOVAHHUB_API::ModuleId rowed = 0, older = 0, page = 0, own = 0;
        assert(registry.Register(&desc, &rowed) == Result::Ok && registry.Get(rowed)->menuRow);
        desc.id = "older";
        desc.size = static_cast<std::uint32_t>(offsetof(ModuleDesc, menuRow));
        assert(registry.Register(&desc, &older) == Result::Ok && !registry.Get(older)->menuRow);
        desc.size = sizeof(desc);
        desc.menuRow = false;
        desc.id = "own";
        assert(registry.Register(&desc, &own) == Result::Ok && !registry.Get(own)->menuRow);
        desc.id = "pageonly";
        assert(registry.Register(&desc, &page, true) == Result::Ok && registry.Get(page)->menuRow);
        for (const auto handle : { rowed, older, own, page }) {
            assert(registry.Unregister(handle) == Result::Ok);
        }
    }

    // The group is ignored, whatever it says.
    {
        auto desc = Stable();
        desc.id = "works";
        desc.group = "Suite";
        assert(registry.Register(&desc, nullptr) == Result::Ok);
        desc.id = "chronicle";
        desc.group = nullptr;
        assert(registry.Register(&desc, nullptr) == Result::Ok);
    }

    // Settings: JSON with a settings array, bounded.
    {
        const auto before = registry.Generation();
        assert(registry.SetSettings(stable, R"({"title":"Stables","settings":[{"key":"names","type":"toggle","value":true}]})") == Result::Ok);
        assert(registry.Generation() > before);
        assert(registry.Get(stable)->settings.find("\"names\"") != std::string::npos);
        assert(registry.SetSettings(stable, "not json") == Result::InvalidArgument);
        assert(registry.SetSettings(stable, R"({"settings":{}})") == Result::InvalidArgument);
        assert(registry.SetSettings(stable, std::string(DovahHub::Modules::kMaxSettingsBytes + 1, ' ')) == Result::InvalidArgument);
        assert(registry.SetSettings(12345, R"({"settings":[]})") == Result::InvalidModule);
    }

    // Unregister: gone, the id free again, the handle never reused.
    {
        assert(registry.Unregister(stable) == Result::Ok);
        assert(!registry.Get(stable) && !registry.Find("stable"));
        assert(registry.Unregister(stable) == Result::InvalidModule);
        assert(registry.Unregister(0) == Result::InvalidModule);
        auto desc = Stable();
        DOVAHHUB_API::ModuleId again = 0;
        assert(registry.Register(&desc, &again) == Result::Ok && again != stable);
    }

    // Registration order is kept, for the order of tabs in a group.
    {
        const auto list = registry.List();
        assert(list.size() == 4 && list[0].id == "damage" && list[1].id == "works" && list[2].id == "chronicle" && list[3].id == "stable");
    }

    // PushJson: dropped before the view exists, checked, and turned into the page's call.
    {
        const auto module = registry.Find("stable")->handle;
        std::string script = "left over";
        assert(registry.PreparePush(module, R"({"renamed":{"name":"Frost"}})", false, script) == Result::NotReady && script.empty());
        assert(registry.PreparePush(module, nullptr, true, script) == Result::InvalidArgument);
        assert(registry.PreparePush(module, "{bad", true, script) == Result::InvalidArgument);
        assert(registry.PreparePush(4242, "{}", true, script) == Result::InvalidModule);
        const std::string big(DovahHub::Modules::kMaxPushBytes + 1, ' ');
        assert(registry.PreparePush(module, big.c_str(), true, script) == Result::InvalidArgument);
        assert(registry.PreparePush(module, R"( {"renamed":{"name":"Frost</script>"}} )", true, script) == Result::Ok);
        assert(script == R"(window.dovahhubModulePush && window.dovahhubModulePush("stable",{"renamed":{"name":"Frost</script>"}});)");
    }

    // AddSection: the three tabs only, a title at most 64 bytes, an empty title removes the block.
    {
        const auto module = registry.Find("stable")->handle;
        const auto before = registry.Generation();
        assert(registry.SetSection(module, "companions", "Horse") == Result::Ok);
        assert(registry.SetSection(module, "bestiary", "Hunted from the saddle") == Result::Ok);
        assert(registry.Generation() > before);
        assert(registry.Get(module)->sections.size() == 2 && registry.Get(module)->sections.at("companions") == "Horse");
        assert(registry.SetSection(module, "companions", "Mount") == Result::Ok && registry.Get(module)->sections.at("companions") == "Mount");
        assert(registry.SetSection(module, "map", "Horse") == Result::InvalidArgument);
        assert(registry.SetSection(module, "people", "Letters") == Result::Ok && registry.SetSection(module, "people", "") == Result::Ok);  // 0.97.0
        assert(registry.SetSection(module, "character", std::string(65, 'x')) == Result::InvalidArgument);
        assert(registry.SetSection(4242, "character", "Horse") == Result::InvalidModule);
        assert(registry.SetSection(module, "bestiary", "") == Result::Ok && !registry.Get(module)->sections.contains("bestiary"));
    }

    // SetSettingStatus: only a "status" setting's key; kept with the module; gone when the schema drops it.
    {
        const auto module = registry.Find("stable")->handle;
        assert(registry.SetSettings(module, R"({"settings":[{"key":"names","type":"toggle"},{"key":"stabled","type":"status","value":"..."}]})") == Result::Ok);
        const auto before = registry.Generation();
        std::string id;
        assert(registry.SetStatus(module, "stabled", "3 horses\nstabled", &id) == Result::Ok && id == "stable");
        assert(registry.Get(module)->statuses.at("stabled") == "3 horses stabled");
        assert(registry.Generation() == before);
        assert(registry.SetStatus(module, "names", "on") == Result::NotFound);
        assert(registry.SetStatus(module, "missing", "x") == Result::NotFound);
        assert(registry.SetStatus(4242, "stabled", "x") == Result::InvalidModule);
        assert(registry.SetStatus(module, "stabled", std::string(300, 'y')) == Result::Ok && registry.Get(module)->statuses.at("stabled").size() == DovahHub::Modules::kMaxStatusLength);
        assert(registry.SetSettings(module, R"({"settings":[{"key":"names","type":"toggle"}]})") == Result::Ok);
        assert(registry.Get(module)->statuses.empty());
    }

    // Callbacks are only ever called by the caller, with copies.
    assert(g_requests == 0);
    std::cout << "PASS module registry: register, duplicate, short descs, groups, settings, sections, statuses, unregister, order\n";
    return 0;
}
