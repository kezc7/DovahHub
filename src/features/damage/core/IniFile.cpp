#include "IniFile.h"

#include <cctype>
#include <vector>

namespace dovah::core
{
    namespace
    {
        [[nodiscard]] std::string_view Trim(std::string_view value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        [[nodiscard]] bool SameKey(std::string_view a, std::string_view b)
        {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
            }
            return true;
        }

        [[nodiscard]] std::string_view SectionName(std::string_view line)
        {
            line = Trim(line);
            if (line.size() < 2 || line.front() != '[' || line.back() != ']') return {};
            return Trim(line.substr(1, line.size() - 2));
        }

        [[nodiscard]] bool IsComment(std::string_view line)
        {
            line = Trim(line);
            return !line.empty() && (line.front() == ';' || line.front() == '#');
        }
    }

    std::optional<std::string> GetIniValue(std::string_view text, std::string_view key)
    {
        std::optional<std::string> result;
        std::size_t start = 0;
        while (start < text.size()) {
            auto end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            const auto line = text.substr(start, end - start);
            start = end + 1;
            if (IsComment(line)) continue;
            const auto equals = line.find('=');
            if (equals != std::string_view::npos && SameKey(Trim(line.substr(0, equals)), key)) result = std::string(Trim(line.substr(equals + 1)));
        }
        return result;
    }

    std::string SetIniValue(std::string_view text, std::string_view section, std::string_view key, std::string_view value)
    {
        const std::string newline = text.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";

        // lines without their endings
        std::vector<std::string> lines;
        std::size_t start = 0;
        while (start < text.size()) {
            auto end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            auto line = text.substr(start, end - start);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            lines.emplace_back(line);
            start = end + 1;
        }
        const bool trailingNewline = !text.empty() && text.back() == '\n';

        // the loader ignores sections and the last copy of a key wins, so change every copy
        bool found = false;
        for (auto& line : lines) {
            if (IsComment(line)) continue;
            const auto equals = line.find('=');
            if (equals == std::string::npos || !SameKey(Trim(std::string_view(line).substr(0, equals)), key)) continue;
            const bool spaced = equals + 1 < line.size() && (line[equals + 1] == ' ' || line[equals + 1] == '\t');
            line = line.substr(0, equals + 1) + (spaced ? " " : "") + std::string(value);
            found = true;
        }

        if (!found) {
            const std::string entry = std::string(key) + " = " + std::string(value);
            std::size_t header = lines.size();
            for (std::size_t i = 0; i < lines.size(); ++i) {
                if (SameKey(SectionName(lines[i]), section)) {
                    header = i;
                    break;
                }
            }
            if (header == lines.size()) {
                if (!lines.empty() && !Trim(lines.back()).empty()) lines.emplace_back();
                lines.push_back("[" + std::string(section) + "]");
                lines.push_back(entry);
            } else {
                // after the section's last non-blank line, before the next header
                std::size_t insert = header + 1;
                for (std::size_t i = header + 1; i < lines.size() && SectionName(lines[i]).empty(); ++i) {
                    if (!Trim(lines[i]).empty()) insert = i + 1;
                }
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert), entry);
            }
        }

        std::string result;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            result += lines[i];
            if (i + 1 < lines.size() || trailingNewline || !found) result += newline;
        }
        return result;
    }
}
