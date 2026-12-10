#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// DHR-19: the armory, designs I've named and kept, shared by every save (docs/DESIGN.md §8). Each is kept as its share
// code, so a design is checked the same way a pasted code is when it is loaded. The file is JSON:
//   {"v":1,"designs":[{"name":"My first arms","code":"DH2-..."}, ...]}
namespace dovah::heraldry
{
    struct Design
    {
        std::string name, code;
        bool        operator==(const Design&) const = default;
    };

    inline constexpr std::size_t kMaxDesigns = 60;
    inline constexpr std::size_t kMaxDesignName = 40;  // characters

    // The designs in a file's text: entries without a name or a readable code are left out, as are names already
    // taken and any past kMaxDesigns. Empty or unreadable text is an empty armory.
    std::vector<Design> ReadArmory(std::string_view a_text);
    std::string         WriteArmory(const std::vector<Design>& a_designs);

    // A name as kept: spaces trimmed and runs of them made one, control characters dropped, at most kMaxDesignName
    // characters. Nullopt when nothing is left.
    std::optional<std::string> CleanDesignName(std::string_view a_name);
    // the design with this name, ignoring case (ASCII), or nullptr
    const Design* FindDesign(const std::vector<Design>& a_designs, std::string_view a_name);
}
