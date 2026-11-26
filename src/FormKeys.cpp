#include "pch.h"
#include "FormKeys.h"
#include <charconv>
#include <cstdio>
#include <mutex>
#include <string_view>
#include <unordered_map>

// DHUB-195: moved from main.cpp's sections as they were, into a translation unit of its own.
// A form's load-order-independent key ("Skyrim.esm|0001A2B3"), written and read.
namespace DovahHub::FormKeys
{
    std::string HexFormId(RE::FormID id)
    {
        char buffer[9]{};
        std::snprintf(buffer, sizeof(buffer), "%08X", id);
        return buffer;
    }

    // Load-order-independent key for a form: plugin and local FormID ("Skyrim.esm|0001A2B3").
    // Location and quest notes are stored under it with a prefix.
    std::string FormKey(const RE::TESForm* form)
    {
        std::string plugin = "Unknown";
        if (auto* file = form->GetFile(0)) {
            plugin = std::string(file->GetFilename());
        }
        return plugin + "|" + HexFormId(form->GetLocalFormID());
    }
    // A plugin's form by its local ID -> the runtime FormID, or 0.
    RE::FormID LookupPluginForm(const std::string& plugin, std::uint32_t local)
    {
        if (plugin.empty() || local == 0) {
            return 0;
        }
        auto* handler = RE::TESDataHandler::GetSingleton();
        auto* form = handler ? handler->LookupForm(local & 0xFFFFFF, plugin) : nullptr;
        return form ? form->GetFormID() : 0;
    }

    // "Plugin.esp|4949B" -> the form's runtime FormID, or 0.
    RE::FormID ResolveFormRef(const nlohmann::json& value)
    {
        if (!value.is_string()) {
            return 0;
        }
        const auto text = value.get<std::string>();
        const auto bar = text.find('|');
        if (bar == std::string::npos || bar == 0 || bar + 1 >= text.size()) {
            return 0;
        }
        std::uint32_t local = 0;
        const char* begin = text.data() + bar + 1;
        const char* end = text.data() + text.size();
        if (begin + 2 <= end && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
            begin += 2;
        }
        const auto [stop, error] = std::from_chars(begin, end, local, 16);
        if (error != std::errc{} || stop != end) {
            return 0;
        }
        return LookupPluginForm(text.substr(0, bar), local);
    }

    // A form by its key, the reverse of FormKey (moved here from hub/Wardrobe.inc).
    RE::TESForm* FormFromKey(std::string_view a_key)
    {
        const auto bar = a_key.rfind('|');
        if (bar == std::string_view::npos) {
            return nullptr;
        }
        std::uint32_t local = 0;
        const auto hex = a_key.substr(bar + 1);
        if (std::from_chars(hex.data(), hex.data() + hex.size(), local, 16).ec != std::errc{}) {
            return nullptr;
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return nullptr;
        }
        if (auto* form = data->LookupForm(local, a_key.substr(0, bar)); form && FormKey(form) == a_key) {
            return form;
        }
        // A key names the file FormKey read (GetFile(0)), which isn't always the defining file (Lydia's
        // is "Update.esm|000A2C94"). Try the same local ID in every loaded file's range and keep the
        // form whose own key matches. Cached per key.
        static std::unordered_map<std::string, RE::FormID> resolved;  // hits only: a reference may not exist yet
        static std::mutex resolvedMutex;
        const std::string key(a_key);
        {
            const std::lock_guard lock{ resolvedMutex };
            if (const auto it = resolved.find(key); it != resolved.end()) {
                return RE::TESForm::LookupByID(it->second);
            }
        }
        RE::TESForm* match = nullptr;
        for (auto* file : data->files) {
            if (!file || (file->GetCompileIndex() == 0xFF && !file->IsLight())) {
                continue;
            }
            const RE::FormID id = file->IsLight()
                ? (0xFE000000u | (static_cast<RE::FormID>(file->GetSmallFileCompileIndex()) << 12) | (local & 0xFFF))
                : ((static_cast<RE::FormID>(file->GetCompileIndex()) << 24) | (local & 0xFFFFFF));
            auto* form = RE::TESForm::LookupByID(id);
            if (form && FormKey(form) == a_key) {
                match = form;
                break;
            }
        }
        if (match) {
            const std::lock_guard lock{ resolvedMutex };
            resolved.emplace(key, match->GetFormID());
            logger::info("DovahHub: {} found as {:08X}", key, match->GetFormID());
        }
        return match;
    }
}
