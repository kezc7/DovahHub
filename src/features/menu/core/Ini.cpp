#include "features/menu/core/Ini.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace DovahMenu::Core
{
    namespace
    {
        std::string_view trim(std::string_view a_text)
        {
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) {
                a_text.remove_prefix(1);
            }
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
                a_text.remove_suffix(1);
            }
            return a_text;
        }

        // DMN-50: a section header's name, by the one rule Parse and SetValue share: a trimmed line that starts
        // with '[', the name trimmed, anything after ']' ignored. A UTF-8 BOM goes before the first line.
        std::optional<std::string_view> headerName(std::string_view a_line, bool a_first)
        {
            if (a_first && a_line.size() >= 3 && static_cast<unsigned char>(a_line[0]) == 0xEF && static_cast<unsigned char>(a_line[1]) == 0xBB &&
                static_cast<unsigned char>(a_line[2]) == 0xBF) {
                a_line.remove_prefix(3);
            }
            a_line = trim(a_line);
            if (a_line.empty() || a_line.front() != '[') {
                return std::nullopt;
            }
            const std::size_t close = a_line.find(']');
            return trim(a_line.substr(1, close == std::string_view::npos ? std::string_view::npos : close - 1));
        }

        bool equalsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs)
        {
            return a_lhs.size() == a_rhs.size() &&
                   std::equal(a_lhs.begin(), a_lhs.end(), a_rhs.begin(), [](char a, char b) {
                       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                   });
        }
    }

    std::optional<std::string> Ini::Section::get(std::string_view a_key) const
    {
        for (const auto& [key, value] : entries) {
            if (equalsIgnoreCase(key, a_key)) {
                return value;
            }
        }
        return std::nullopt;
    }

    Ini Ini::Parse(std::string_view a_text)
    {
        Ini ini;
        if (a_text.size() >= 3 && static_cast<unsigned char>(a_text[0]) == 0xEF && static_cast<unsigned char>(a_text[1]) == 0xBB &&
            static_cast<unsigned char>(a_text[2]) == 0xBF) {
            a_text.remove_prefix(3);
        }
        Section* current = nullptr;
        std::size_t pos = 0;
        while (pos <= a_text.size()) {
            const std::size_t eol = a_text.find('\n', pos);
            std::string_view line = a_text.substr(pos, eol == std::string_view::npos ? std::string_view::npos : eol - pos);
            pos = eol == std::string_view::npos ? a_text.size() + 1 : eol + 1;
            line = trim(line);
            if (line.empty() || line.front() == ';' || line.front() == '#') {
                continue;
            }
            if (const auto name = headerName(line, false)) {
                ini.m_sections.push_back(Section{ std::string(*name), {} });
                current = &ini.m_sections.back();
                continue;
            }
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos) {
                continue;
            }
            if (!current) {
                ini.m_sections.push_back(Section{ "", {} });
                current = &ini.m_sections.back();
            }
            auto value = trim(line.substr(eq + 1));
            bool quoted = false;
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '"') { quoted = !quoted; }
                if (!quoted && i > 0 && (value[i] == ';' || value[i] == '#') && std::isspace(static_cast<unsigned char>(value[i - 1]))) {
                    value = trim(value.substr(0, i)); break;
                }
            }
            current->entries.emplace_back(std::string(trim(line.substr(0, eq))), std::string(value));
        }
        return ini;
    }

    const Ini::Section* Ini::section(std::string_view a_name) const
    {
        for (const auto& section : m_sections) {
            if (equalsIgnoreCase(section.name, a_name)) {
                return &section;
            }
        }
        return nullptr;
    }

    std::optional<std::string> Ini::get(std::string_view a_section, std::string_view a_key) const
    {
        const auto* s = section(a_section);
        return s ? s->get(a_key) : std::nullopt;
    }

    std::string Ini::getString(std::string_view a_section, std::string_view a_key, std::string_view a_default) const
    {
        const auto value = get(a_section, a_key);
        return value ? *value : std::string(a_default);
    }

    bool Ini::getBool(std::string_view a_section, std::string_view a_key, bool a_default) const
    {
        const auto value = get(a_section, a_key);
        if (!value) {
            return a_default;
        }
        const auto v = trim(*value);
        if (equalsIgnoreCase(v, "true") || equalsIgnoreCase(v, "yes") || equalsIgnoreCase(v, "on") || v == "1") {
            return true;
        }
        if (equalsIgnoreCase(v, "false") || equalsIgnoreCase(v, "no") || equalsIgnoreCase(v, "off") || v == "0") {
            return false;
        }
        return a_default;
    }
    std::string Ini::SetValue(std::string_view a_text, std::string_view a_section, std::string_view a_key, std::string_view a_value)
    {
        const auto lower = [](std::string_view a_in) {
            std::string out(a_in);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        };
        const auto blank = [](const std::string& a_line) { return a_line.find_first_not_of(" \t") == std::string::npos; };

        const bool crlf = a_text.find("\r\n") != std::string_view::npos || a_text.empty();
        std::vector<std::string> lines;
        {
            std::size_t pos = 0;
            while (pos <= a_text.size()) {
                const auto eol = a_text.find('\n', pos);
                std::string line(a_text.substr(pos, eol == std::string_view::npos ? std::string_view::npos : eol - pos));
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                lines.push_back(std::move(line));
                if (eol == std::string_view::npos) {
                    break;
                }
                pos = eol + 1;
            }
            if (!lines.empty() && lines.back().empty()) {
                lines.pop_back();
            }
        }

        const std::string keyLower = lower(a_key);
        const std::string newLine = std::string(a_key) + "=" + std::string(a_value);
        std::size_t sectionStart = std::string::npos;
        std::size_t sectionEnd = lines.size();
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (const auto name = headerName(lines[i], i == 0)) {
                if (sectionStart != std::string::npos) {
                    sectionEnd = i;
                    break;
                }
                if (equalsIgnoreCase(*name, trim(a_section))) {
                    sectionStart = i;
                }
            }
        }
        if (sectionStart == std::string::npos) {
            if (a_value.empty()) {
                return std::string(a_text);  // nothing to remove
            }
            if (!lines.empty() && !blank(lines.back())) {
                lines.push_back("");
            }
            lines.push_back("[" + std::string(a_section) + "]");
            sectionStart = lines.size() - 1;
            sectionEnd = lines.size();
        }

        bool replaced = false;
        for (std::size_t i = sectionStart + 1; i < sectionEnd; ++i) {
            const auto& line = lines[i];
            const auto first = line.find_first_not_of(" \t");
            const auto eq = line.find('=');
            if (eq == std::string::npos || first == std::string::npos || line[first] == ';' || line[first] == '#') {
                continue;
            }
            std::string key = line.substr(0, eq);
            key.erase(0, key.find_first_not_of(" \t"));
            key.erase(key.find_last_not_of(" \t") + 1);
            if (lower(key) == keyLower) {
                if (a_value.empty() || replaced) {
                    lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i));
                    --i;
                    --sectionEnd;
                } else {
                    lines[i] = key + "=" + std::string(a_value);  // the file's own spelling of the key
                }
                replaced = true;
            }
        }
        if (!replaced && !a_value.empty()) {
            std::size_t insertAt = sectionEnd;
            while (insertAt > sectionStart + 1 && blank(lines[insertAt - 1])) {
                --insertAt;
            }
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insertAt), newLine);
        }

        std::string out;
        for (const auto& line : lines) {
            out += line;
            out += crlf ? "\r\n" : "\n";
        }
        return out;
    }
}
