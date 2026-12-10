#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace dovah::core
{
    // Changes one key and leaves every other line, comment and blank line alone.
    // A missing key goes at the end of its section, a missing section at the end.
    [[nodiscard]] std::string SetIniValue(std::string_view text, std::string_view section, std::string_view key,
                                          std::string_view value);
    // the key's value, trimmed; like the loader, the last copy wins and sections don't matter
    [[nodiscard]] std::optional<std::string> GetIniValue(std::string_view text, std::string_view key);
}
