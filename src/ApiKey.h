#pragma once
// The module API's key form for a form ("Skyrim.esm|0x13BAB"), from DovahHub's own FormKey
// ("Skyrim.esm|00013BAB"); anything else is returned as it is. The API's calls read either form.
// No game types here, so the native tests can use it.
#include <charconv>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace DovahHub
{
    inline std::string ApiKey(std::string_view a_formKey)
    {
        const auto bar = a_formKey.rfind('|');
        if (bar == std::string_view::npos || bar + 1 >= a_formKey.size()) {
            return std::string(a_formKey);
        }
        const auto hex = a_formKey.substr(bar + 1);
        std::uint32_t local = 0;
        const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), local, 16);
        if (error != std::errc{} || end != hex.data() + hex.size()) {
            return std::string(a_formKey);
        }
        return std::format("{}|0x{:X}", a_formKey.substr(0, bar), local);
    }
}
