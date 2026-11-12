#pragma once

// The modules other SKSE plugins register through DovahHub_API.h. Plain data under one mutex, held
// only to copy in or out: callbacks are always called by the caller after the copy, never under the
// lock. No game types, so tests/module-registry.cpp builds it on its own.

#define DOVAHHUB_API_NO_LOADER
#include "api/DovahHub_API.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::Modules
{
    using DOVAHHUB_API::ModuleId;
    using DOVAHHUB_API::Result;

    inline constexpr std::size_t kMaxModules = 64;
    inline constexpr std::size_t kMaxIdLength = 32;
    inline constexpr std::size_t kMaxTextLength = 64;
    inline constexpr std::size_t kMaxPushBytes = 1024 * 1024;
    inline constexpr std::size_t kMaxSettingsBytes = 64 * 1024;
    inline constexpr std::size_t kMaxStatusLength = 200;
    // The tabs AddSection can put a module's block on.
    inline constexpr std::string_view kSectionTabs[] = { "companions", "character", "bestiary", "people", "family" };

    struct Module
    {
        ModuleId handle = 0;
        std::string id;        // lower-case slug
        std::string tab;       // empty: settings-only
        std::string pageDir;   // "modules/<id>/", always ending in '/'; empty when there is no tab
        std::string version;
        DOVAHHUB_API::ModuleRequestFn onRequest = nullptr;
        DOVAHHUB_API::EventFn onEvent = nullptr;
        void* user = nullptr;
        std::string settings;  // AddSettings's schema, checked JSON; empty when none
        bool fromManifest = false;  // a modules/<id>/module.json with no DLL behind it
        bool menuRow = false;       // gets a "DovahHub > tab" DovahMenu entry (page-only modules always do)
        std::map<std::string, std::string> sections;  // AddSection: tab id -> block title
        std::map<std::string, std::string> statuses;  // SetSettingStatus: "status" setting key -> text
    };

    // [a-z0-9_-], 1..32.
    bool IsSlug(std::string_view text);
    // Relative, no "..", no drive or leading slash, [A-Za-z0-9_./-]; returned with a trailing '/'.
    std::optional<std::string> CleanPageDir(std::string_view text);
    bool IsJson(std::string_view text);

    class Registry
    {
    public:
        // Copies the desc, reading only the fields `size` covers. The desc's group is not kept: every
        // module tab goes under Integrations. a_fromManifest marks a page-only module DovahHub
        // registered itself from module.json.
        Result Register(const DOVAHHUB_API::ModuleDesc* a_desc, ModuleId* a_out, bool a_fromManifest = false);
        Result Unregister(ModuleId a_module);
        Result SetSettings(ModuleId a_module, std::string_view a_schema);
        // AddSection: InvalidArgument for a tab not in kSectionTabs or a title over 64 bytes; an empty
        // title removes the block.
        Result SetSection(ModuleId a_module, std::string_view a_tab, std::string_view a_title);
        // SetSettingStatus: NotFound unless the module's settings have a "status" setting with that key.
        // Not a registry change for Generation(): the page is told directly.
        Result SetStatus(ModuleId a_module, std::string_view a_key, std::string_view a_text, std::string* a_moduleId = nullptr);

        // PushJson's checks, and the script that delivers it: InvalidArgument for nullptr, over 1 MiB
        // or not JSON; InvalidModule for an unknown module; NotReady before the view exists.
        Result PreparePush(ModuleId a_module, const char* a_json, bool a_viewReady, std::string& a_script) const;

        std::optional<Module> Get(ModuleId a_module) const;
        std::optional<Module> Find(std::string_view a_id) const;  // any case
        std::vector<Module> List() const;  // registration order
        // Bumped by every change, so a sender can tell the page's copy is out of date.
        std::uint64_t Generation() const;
        void Clear();  // tests

    private:
        mutable std::mutex mutex_;
        std::vector<Module> modules_;
        ModuleId next_ = 1;
        std::uint64_t generation_ = 1;
    };

    Registry& Modules();
}
