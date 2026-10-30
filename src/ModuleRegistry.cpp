#ifndef DOVAHHUB_MODULE_TEST
#    include "pch.h"
#endif
#include "ModuleRegistry.h"

#include "third_party/nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace DovahHub::Modules
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        // A display string: no control characters, bounded.
        std::string Text(const char* a_value)
        {
            std::string out;
            for (const char* p = a_value; p && *p && out.size() < kMaxTextLength; ++p) {
                out.push_back(static_cast<unsigned char>(*p) < 0x20 ? ' ' : *p);
            }
            return out;
        }

        // Whether the caller's desc (size bytes of it) holds the field at a_offset.
        bool Covers(const DOVAHHUB_API::ModuleDesc* a_desc, std::size_t a_offset, std::size_t a_width)
        {
            return a_desc->size >= a_offset + a_width;
        }
    }

    bool IsSlug(std::string_view text)
    {
        return !text.empty() && text.size() <= kMaxIdLength &&
               std::all_of(text.begin(), text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
    }

    std::optional<std::string> CleanPageDir(std::string_view text)
    {
        std::string dir(text);
        std::replace(dir.begin(), dir.end(), '\\', '/');
        if (dir.empty() || dir.size() > 128 || dir.front() == '/' || dir.find(':') != std::string::npos) {
            return std::nullopt;
        }
        if (!std::all_of(dir.begin(), dir.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '/'; })) {
            return std::nullopt;
        }
        if (dir.back() != '/') {
            dir.push_back('/');
        }
        // No "..", "." or empty parts.
        std::size_t start = 0;
        while (start < dir.size()) {
            const auto end = dir.find('/', start);
            const auto part = std::string_view(dir).substr(start, end - start);
            if (part.empty() || part == "." || part == "..") {
                return std::nullopt;
            }
            start = end + 1;
        }
        return dir;
    }

    std::optional<std::string> CoreGroup(std::string_view text)
    {
        const auto lower = Lower(text);
        for (const auto group : kCoreGroups) {
            if (lower == group) {
                return std::string(group);
            }
        }
        return std::nullopt;
    }

    bool IsJson(std::string_view text)
    {
        return nlohmann::json::accept(text);
    }

    Result Registry::Register(const DOVAHHUB_API::ModuleDesc* a_desc, ModuleId* a_out, bool a_fromManifest)
    {
        using Desc = DOVAHHUB_API::ModuleDesc;
        if (a_out) {
            *a_out = 0;
        }
        if (!a_desc || !Covers(a_desc, offsetof(Desc, onRequest), sizeof(Desc::onRequest)) || !a_desc->onRequest) {
            return Result::InvalidArgument;
        }
        // Ids are kept in lower case, so "Stable" after "stable" is a duplicate.
        if (!a_desc->id || !IsSlug(Lower(a_desc->id))) {
            return Result::InvalidArgument;
        }
        Module module;
        module.id = Lower(a_desc->id);
        module.tab = Text(a_desc->tab);
        if (a_desc->tab && module.tab.find_first_not_of(' ') == std::string::npos) {
            return Result::InvalidArgument;  // a tab with no title
        }
        if (!module.tab.empty()) {
            const auto dir = a_desc->pageDir ? CleanPageDir(a_desc->pageDir) : std::nullopt;
            if (!dir) {
                return Result::InvalidArgument;
            }
            module.pageDir = *dir;
            const auto group = Text(a_desc->group);
            if (const auto core = group.empty() ? std::optional<std::string>("collections") : CoreGroup(group)) {
                module.group = *core;
                module.coreGroup = true;
            } else {
                module.group = group;
            }
        }
        module.version = Text(a_desc->version);
        module.onRequest = a_desc->onRequest;
        if (Covers(a_desc, offsetof(Desc, onEvent), sizeof(Desc::onEvent))) {
            module.onEvent = a_desc->onEvent;
        }
        if (Covers(a_desc, offsetof(Desc, user), sizeof(Desc::user))) {
            module.user = a_desc->user;
        }
        module.fromManifest = a_fromManifest;

        const std::lock_guard lock{ mutex_ };
        for (const auto& existing : modules_) {
            if (existing.id == module.id) {
                return Result::Duplicate;
            }
        }
        if (modules_.size() >= kMaxModules) {
            return Result::InvalidArgument;
        }
        module.handle = next_++;
        if (a_out) {
            *a_out = module.handle;
        }
        modules_.push_back(std::move(module));
        ++generation_;
        return Result::Ok;
    }

    Result Registry::Unregister(ModuleId a_module)
    {
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) {
            return Result::InvalidModule;
        }
        modules_.erase(it);
        ++generation_;
        return Result::Ok;
    }

    Result Registry::SetSettings(ModuleId a_module, std::string_view a_schema)
    {
        if (a_schema.size() > kMaxSettingsBytes) {
            return Result::InvalidArgument;
        }
        const auto schema = nlohmann::json::parse(a_schema, nullptr, false);
        if (!schema.is_object() || !schema.contains("settings") || !schema["settings"].is_array()) {
            return Result::InvalidArgument;
        }
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) {
            return Result::InvalidModule;
        }
        it->settings = schema.dump();
        ++generation_;
        return Result::Ok;
    }

    Result Registry::PreparePush(ModuleId a_module, const char* a_json, bool a_viewReady, std::string& a_script) const
    {
        a_script.clear();
        if (!a_json) {
            return Result::InvalidArgument;
        }
        const auto module = Get(a_module);
        if (!module) {
            return Result::InvalidModule;
        }
        std::size_t length = 0;
        while (length <= kMaxPushBytes && a_json[length]) {
            ++length;
        }
        if (length > kMaxPushBytes) {
            return Result::InvalidArgument;
        }
        if (!a_viewReady) {
            return Result::NotReady;
        }
        const auto parsed = nlohmann::json::parse(std::string_view(a_json, length), nullptr, false);
        if (parsed.is_discarded()) {
            return Result::InvalidArgument;
        }
        const auto dump = [](const nlohmann::json& a_value) { return a_value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace); };
        a_script = "window.dovahhubModulePush && window.dovahhubModulePush(" + dump(module->id) + "," + dump(parsed) + ");";
        return Result::Ok;
    }

    std::optional<Module> Registry::Get(ModuleId a_module) const
    {
        const std::lock_guard lock{ mutex_ };
        for (const auto& module : modules_) {
            if (module.handle == a_module && a_module != 0) {
                return module;
            }
        }
        return std::nullopt;
    }

    std::optional<Module> Registry::Find(std::string_view a_id) const
    {
        const auto wanted = Lower(a_id);
        const std::lock_guard lock{ mutex_ };
        for (const auto& module : modules_) {
            if (module.id == wanted) {
                return module;
            }
        }
        return std::nullopt;
    }

    std::vector<Module> Registry::List() const
    {
        const std::lock_guard lock{ mutex_ };
        return modules_;
    }

    std::uint64_t Registry::Generation() const
    {
        const std::lock_guard lock{ mutex_ };
        return generation_;
    }

    void Registry::Clear()
    {
        const std::lock_guard lock{ mutex_ };
        modules_.clear();
        ++generation_;
    }

    Registry& Modules()
    {
        static Registry registry;
        return registry;
    }
}
