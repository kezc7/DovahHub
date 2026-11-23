#include "pch.h"
#include "FormKeys.h"
#include <charconv>
#include <cstdio>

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
}
