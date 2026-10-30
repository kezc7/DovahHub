#pragma once

// The modules other SKSE plugins register through DovahHub_API.h. Plain data under one mutex, held
// only to copy in or out: callbacks are always called by the caller after the copy, never under the
// lock. No game types, so tests/module-registry.cpp builds it on its own.

#define DOVAHHUB_API_NO_LOADER
#include "api/DovahHub_API.h"

#include <cstdint>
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

    // The core groups, as the page's data-group names. Anything else is a new group.
    inline constexpr std::string_view kCoreGroups[] = { "people", "character", "journey", "collections", "settings" };

    struct Module
    {
        ModuleId handle = 0;
        std::string id;        // lower-case slug
        std::string tab;       // empty: settings-only
        std::string group;     // a core group name (lower case) or the new group's title as given
        bool coreGroup = false;
        std::string pageDir;   // "modules/<id>/", always ending in '/'; empty when there is no tab
        std::string version;
        DOVAHHUB_API::ModuleRequestFn onRequest = nullptr;
        DOVAHHUB_API::EventFn onEvent = nullptr;
        void* user = nullptr;
        std::string settings;  // AddSettings's schema, checked JSON; empty when none
        bool fromManifest = false;  // a modules/<id>/module.json with no DLL behind it
    };

    // [a-z0-9_-], 1..32.
    bool IsSlug(std::string_view text);
    // Relative, no "..", no drive or leading slash, [A-Za-z0-9_./-]; returned with a trailing '/'.
    std::optional<std::string> CleanPageDir(std::string_view text);
    // A core group's name for "People", "character", ...; nullopt for anything else.
    std::optional<std::string> CoreGroup(std::string_view text);
    bool IsJson(std::string_view text);

    class Registry
    {
    public:
        // Copies the desc, reading only the fields `size` covers. a_fromManifest marks a page-only
        // module DovahHub registered itself from module.json.
        Result Register(const DOVAHHUB_API::ModuleDesc* a_desc, ModuleId* a_out, bool a_fromManifest = false);
        Result Unregister(ModuleId a_module);
        Result SetSettings(ModuleId a_module, std::string_view a_schema);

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
