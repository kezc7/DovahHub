#ifndef DOVAHHUB_MODULE_TEST
#    include "pch.h"
#endif
#include "ModuleRegistry.h"

#include "third_party/nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <utility>

namespace DovahHub::Modules
{
    namespace
    {
        thread_local ModuleId g_activeCallModule = 0;

        std::string JsonString(const nlohmann::json& a_obj, const char* a_key)
        {
            return a_obj.contains(a_key) && a_obj[a_key].is_string() ? a_obj[a_key].get<std::string>() : std::string();
        }

        bool JsonBool(const nlohmann::json& a_obj, const char* a_key, bool a_default)
        {
            return a_obj.contains(a_key) && a_obj[a_key].is_boolean() ? a_obj[a_key].get<bool>() : a_default;
        }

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

        // Like Text, for longer strings that are already sized: control characters become spaces and a
        // cut never splits a UTF-8 character.
        std::string Clip(std::string_view a_value, std::size_t a_max)
        {
            auto cut = (std::min)(a_value.size(), a_max);
            if (cut < a_value.size()) {
                while (cut && (static_cast<unsigned char>(a_value[cut]) & 0xC0) == 0x80) {
                    --cut;
                }
            }
            std::string out(a_value.substr(0, cut));
            for (auto& c : out) {
                if (static_cast<unsigned char>(c) < 0x20) {
                    c = ' ';
                }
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

    bool IsJson(std::string_view text)
    {
        return nlohmann::json::accept(text);
    }

    namespace
    {
        bool IsRequestName(const nlohmann::json& a_value)
        {
            if (!a_value.is_string()) return false;
            const auto& text = a_value.get_ref<const std::string&>();
            return !text.empty() && text.size() <= 64 &&
                   std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '.' || c == '-'; });
        }
    }

    namespace
    {
        // At most a_max bytes, never cut inside a UTF-8 character.
        std::string CutText(std::string a_text, std::size_t a_max)
        {
            if (a_text.size() <= a_max) return a_text;
            std::size_t cut = a_max;
            while (cut > 0 && (static_cast<unsigned char>(a_text[cut]) & 0xC0) == 0x80) --cut;
            a_text.resize(cut);
            return a_text;
        }

    }

    bool IsArmsKey(std::string_view a_key)
    {
        if (a_key == "player") return true;
        const auto bar = a_key.find('|');
        if (bar == std::string_view::npos || bar == 0 || bar > 100 || a_key.find('|', bar + 1) != std::string_view::npos) return false;
        const auto hex = a_key.substr(bar + 1);
        if (hex.size() < 3 || hex.size() > 10 || !hex.starts_with("0x")) return false;
        return std::all_of(hex.begin() + 2, hex.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); });
    }

    std::optional<std::string> CleanGallery(std::string_view a_reply)
    {
        const auto reply = nlohmann::json::parse(a_reply, nullptr, false);
        if (!reply.is_array()) return std::nullopt;
        const auto text = [](const nlohmann::json& a_row, const char* a_key, std::size_t a_max) {
            return a_row.contains(a_key) && a_row[a_key].is_string() ? CutText(a_row[a_key].get<std::string>(), a_max) : std::string();
        };
        nlohmann::json out = nlohmann::json::array();
        std::vector<std::string> seen;
        for (const auto& row : reply) {
            if (out.size() >= kMaxGalleryShields) break;
            if (!row.is_object()) continue;
            const auto key = text(row, "key", 120);
            if (!IsArmsKey(key) || std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
            auto name = text(row, "name", 80);
            if (name.empty()) continue;
            seen.push_back(key);
            nlohmann::json shield{ { "key", key }, { "name", std::move(name) }, { "caption", text(row, "caption", 60) }, { "blazon", text(row, "blazon", 200) } };
            const auto action = text(row, "action", 33);
            auto label = text(row, "actionLabel", 40);
            if (IsSlug(action) && !label.empty()) {
                shield["action"] = action;
                shield["actionLabel"] = std::move(label);
            }
            out.push_back(std::move(shield));
        }
        return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    std::optional<Remote> ParseRemote(std::string_view a_json)
    {
        const auto json = nlohmann::json::parse(a_json, nullptr, false);
        if (!json.is_object()) return std::nullopt;
        Remote out;
        if (json.contains("reads")) {
            if (!json["reads"].is_array() || json["reads"].size() > 32) return std::nullopt;
            for (const auto& read : json["reads"]) {
                if (!IsRequestName(read)) return std::nullopt;
                const auto name = read.get<std::string>();
                if (name == "setting" || name == "action" || name == "sectionAction") return std::nullopt;  // writes are never reads
                out.reads.push_back(name);
            }
        }
        if (json.contains("actions")) {
            if (!json["actions"].is_array() || json["actions"].size() > kMaxRemoteActions) return std::nullopt;
            for (const auto& row : json["actions"]) {
                if (!row.is_object() || !row.contains("request") || !IsRequestName(row["request"])) return std::nullopt;
                RemoteAction action;
                action.request = row["request"].get<std::string>();
                action.title = JsonString(row, "title");
                if (action.title.find_first_not_of(' ') == std::string::npos || action.title.size() > 40) return std::nullopt;
                action.confirmText = JsonString(row, "confirmText");
                if (action.confirmText.size() > 160) return std::nullopt;
                action.confirm = JsonBool(row, "confirm", false);
                action.quick = JsonBool(row, "quick", true);
                if (row.contains("payload")) {
                    if (!row["payload"].is_object()) return std::nullopt;
                    action.payload = row["payload"].dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                    if (action.payload.size() > 2048) return std::nullopt;
                }
                out.actions.push_back(std::move(action));
            }
        }
        return out;
    }

    RemoteVerdict JudgeRemote(const Remote& a_remote, std::string_view a_request)
    {
        if (a_request == "settings") return RemoteVerdict::Read;
        if (std::find(a_remote.reads.begin(), a_remote.reads.end(), a_request) != a_remote.reads.end()) return RemoteVerdict::Read;
        for (const auto& action : a_remote.actions) {
            if (action.request == a_request) return RemoteVerdict::Action;
        }
        return RemoteVerdict::Refused;
    }

    Result Registry::SetMapLayer(ModuleId a_module, std::string_view a_layer, std::string_view a_title)
    {
        if (!IsSlug(a_layer) || a_title.size() > kMaxTextLength) return Result::InvalidArgument;
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) return Result::InvalidModule;
        const auto title = Clip(a_title, kMaxTextLength);
        if (title.find_first_not_of(' ') == std::string::npos) {
            it->mapLayers.erase(std::string(a_layer));
        } else {
            if (!it->mapLayers.contains(std::string(a_layer)) && it->mapLayers.size() >= kMaxMapLayers) return Result::InvalidArgument;
            it->mapLayers[std::string(a_layer)] = title;
        }
        ++generation_;
        return Result::Ok;
    }

    Result Registry::SetRemote(ModuleId a_module, std::string_view a_json)
    {
        auto remote = ParseRemote(a_json);
        if (!remote) return Result::InvalidArgument;
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) return Result::InvalidModule;
        it->remote = std::move(*remote);
        ++generation_;
        return Result::Ok;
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
        module.menuRow = a_fromManifest || (Covers(a_desc, offsetof(Desc, menuRow), sizeof(Desc::menuRow)) && a_desc->menuRow);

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
        slots_[module.handle] = {};
        ++generation_;
        return Result::Ok;
    }

    Result Registry::Unregister(ModuleId a_module)
    {
        std::unique_lock lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) {
            return Result::InvalidModule;
        }
        modules_.erase(it);
        ++generation_;
        if (const auto slot = slots_.find(a_module); slot != slots_.end()) {
            slot->second.removing = true;
            if (g_activeCallModule != a_module) {
                cv_.wait_for(lock, std::chrono::seconds(2), [&]() { return slot->second.inFlight == 0; });
            }
            if (slot->second.inFlight == 0) {
                slots_.erase(slot);
            }
        }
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
        it->settings = schema.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        // A status whose setting is gone goes with it.
        for (auto status = it->statuses.begin(); status != it->statuses.end();) {
            const bool kept = std::any_of(schema["settings"].begin(), schema["settings"].end(), [&](const nlohmann::json& a_setting) {
                return a_setting.is_object() && JsonString(a_setting, "type") == "status" && JsonString(a_setting, "key") == status->first;
            });
            status = kept ? std::next(status) : it->statuses.erase(status);
        }
        ++generation_;
        return Result::Ok;
    }

    Result Registry::SetSection(ModuleId a_module, std::string_view a_tab, std::string_view a_title)
    {
        if (std::find(std::begin(kSectionTabs), std::end(kSectionTabs), a_tab) == std::end(kSectionTabs) || a_title.size() > kMaxTextLength) {
            return Result::InvalidArgument;
        }
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) {
            return Result::InvalidModule;
        }
        const auto title = Clip(a_title, kMaxTextLength);
        if (title.find_first_not_of(' ') == std::string::npos) {
            it->sections.erase(std::string(a_tab));
        } else {
            it->sections[std::string(a_tab)] = title;
        }
        ++generation_;
        return Result::Ok;
    }

    Result Registry::SetStatus(ModuleId a_module, std::string_view a_key, std::string_view a_text, std::string* a_moduleId)
    {
        const std::lock_guard lock{ mutex_ };
        const auto it = std::find_if(modules_.begin(), modules_.end(), [a_module](const Module& m) { return m.handle == a_module; });
        if (a_module == 0 || it == modules_.end()) {
            return Result::InvalidModule;
        }
        const auto schema = nlohmann::json::parse(it->settings.empty() ? std::string_view("{}") : std::string_view(it->settings), nullptr, false);
        const auto& settings = schema.is_object() && schema.contains("settings") && schema["settings"].is_array() ? schema["settings"] : nlohmann::json::array();
        const bool found = std::any_of(settings.begin(), settings.end(), [&](const nlohmann::json& a_setting) {
            return a_setting.is_object() && JsonString(a_setting, "type") == "status" && JsonString(a_setting, "key") == a_key;
        });
        if (!found) {
            return Result::NotFound;
        }
        it->statuses[std::string(a_key)] = Clip(a_text, kMaxStatusLength);
        if (a_moduleId) {
            *a_moduleId = it->id;
        }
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

    Registry::CallGuard::CallGuard(Registry* a_registry, Module a_module, ModuleId a_prevTls) :
        registry_(a_registry), module_(std::move(a_module)), prevTls_(a_prevTls)
    {}

    Registry::CallGuard::CallGuard(CallGuard&& a_other) noexcept :
        registry_(std::exchange(a_other.registry_, nullptr)),
        module_(std::move(a_other.module_)),
        prevTls_(std::exchange(a_other.prevTls_, 0))
    {
        a_other.module_.reset();
    }

    Registry::CallGuard& Registry::CallGuard::operator=(CallGuard&& a_other) noexcept
    {
        if (this != &a_other) {
            if (registry_ && module_) {
                registry_->LeaveCall(module_->handle, prevTls_);
            }
            registry_ = std::exchange(a_other.registry_, nullptr);
            module_ = std::move(a_other.module_);
            prevTls_ = std::exchange(a_other.prevTls_, 0);
            a_other.module_.reset();
        }
        return *this;
    }

    Registry::CallGuard::~CallGuard()
    {
        if (registry_ && module_) {
            registry_->LeaveCall(module_->handle, prevTls_);
        }
    }

    Registry::CallGuard Registry::EnterCall(ModuleId a_module)
    {
        if (a_module == 0) {
            return {};
        }
        const std::lock_guard lock{ mutex_ };
        const auto slot = slots_.find(a_module);
        if (slot == slots_.end() || slot->second.removing) {
            return {};
        }
        for (const auto& module : modules_) {
            if (module.handle == a_module) {
                ++slot->second.inFlight;
                const auto prev = std::exchange(g_activeCallModule, a_module);
                return CallGuard(this, module, prev);
            }
        }
        return {};
    }

    Registry::CallGuard Registry::FindAndEnterCall(std::string_view a_id)
    {
        const auto wanted = Lower(a_id);
        const std::lock_guard lock{ mutex_ };
        for (const auto& module : modules_) {
            if (module.id == wanted) {
                const auto slot = slots_.find(module.handle);
                if (slot == slots_.end() || slot->second.removing) {
                    return {};
                }
                ++slot->second.inFlight;
                const auto prev = std::exchange(g_activeCallModule, module.handle);
                return CallGuard(this, module, prev);
            }
        }
        return {};
    }

    void Registry::LeaveCall(ModuleId a_module, ModuleId a_prevTls)
    {
        g_activeCallModule = a_prevTls;
        {
            const std::lock_guard lock{ mutex_ };
            if (const auto slot = slots_.find(a_module); slot != slots_.end()) {
                if (slot->second.inFlight > 0) {
                    --slot->second.inFlight;
                }
                if (slot->second.removing && slot->second.inFlight == 0) {
                    slots_.erase(slot);
                }
            }
        }
        cv_.notify_all();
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
        slots_.clear();
        ++generation_;
    }

    Registry& Modules()
    {
        static Registry registry;
        return registry;
    }
}
