#pragma once
// DHUB-195: a form's key, "Plugin.esp|0001A2B3", written and read (src/FormKeys.cpp). Game thread.
#include <cstdint>
#include <string>
#include <string_view>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::FormKeys
{
    // Eight upper-case hex digits.
    std::string HexFormId(RE::FormID id);
    // The form's plugin and local FormID.
    std::string FormKey(const RE::TESForm* form);
    // A plugin's form by its local ID -> the runtime FormID, or 0.
    RE::FormID LookupPluginForm(const std::string& plugin, std::uint32_t local);
    // "Plugin.esp|4949B" (a JSON string) -> the runtime FormID, or 0.
    RE::FormID ResolveFormRef(const nlohmann::json& value);
    // A form by its key (the reverse of FormKey), or null; a key that names the file FormKey read, not the defining
    // file, is found by trying each loaded file. Cached per key.
    RE::TESForm* FormFromKey(std::string_view a_key);
}
