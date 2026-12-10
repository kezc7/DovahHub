#pragma once
// A plain INI reader: [sections], key=value, ';' and '#' comments. Keys are case-insensitive.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core
{
    class Ini
    {
    public:
        struct Section
        {
            std::string name;
            std::vector<std::pair<std::string, std::string>> entries;  // in file order

            std::optional<std::string> get(std::string_view a_key) const;
        };

        static Ini Parse(std::string_view a_text);

        // Set (or, with an empty value, remove) one key=value line in INI text, keeping the rest of the
        // file as it is: comments, order and line endings. A missing section is appended; a new key goes
        // after the section's last non-blank line; an existing key keeps its spelling. Returns the new text.
        static std::string SetValue(std::string_view a_text, std::string_view a_section, std::string_view a_key, std::string_view a_value);

        const Section* section(std::string_view a_name) const;
        const std::vector<Section>& sections() const { return m_sections; }
        std::optional<std::string> get(std::string_view a_section, std::string_view a_key) const;
        std::string getString(std::string_view a_section, std::string_view a_key, std::string_view a_default) const;
        bool getBool(std::string_view a_section, std::string_view a_key, bool a_default) const;

    private:
        std::vector<Section> m_sections;
    };
}
