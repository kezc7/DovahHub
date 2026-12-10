#include "core/heraldry/Armory.h"

#include <algorithm>

#include "core/Json.h"
#include "core/heraldry/ShareCode.h"

namespace dovah::heraldry
{
    namespace
    {
        bool SameName(std::string_view a, std::string_view b)
        {
            const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
            return a.size() == b.size() && std::ranges::equal(a, b, {}, lower, lower);
        }
    }

    std::optional<std::string> CleanDesignName(std::string_view a_name)
    {
        std::string out;
        std::size_t chars = 0;
        bool        space = false;
        for (std::size_t i = 0; i < a_name.size(); ++i) {
            const auto c = static_cast<unsigned char>(a_name[i]);
            const bool lead = (c & 0xC0) != 0x80;
            if (c < 0x20 || c == 0x7F || c == ' ') {
                space = !out.empty();
                continue;
            }
            if (lead) {
                if (chars + (space ? 1 : 0) >= kMaxDesignName) break;
                if (space) out += ' ', ++chars;
                space = false;
                ++chars;
            }
            out += static_cast<char>(c);
        }
        if (out.empty()) return std::nullopt;
        return out;
    }

    const Design* FindDesign(const std::vector<Design>& a_designs, std::string_view a_name)
    {
        const auto it = std::ranges::find_if(a_designs, [&](const Design& d) { return SameName(d.name, a_name); });
        return it == a_designs.end() ? nullptr : &*it;
    }

    std::vector<Design> ReadArmory(std::string_view a_text)
    {
        std::vector<Design> out;
        const auto          parsed = json::Parse(a_text);
        if (!parsed) return out;
        for (const auto& item : (*parsed)["designs"].Items()) {
            if (out.size() >= kMaxDesigns) break;
            if (!item["name"].IsString() || !item["code"].IsString()) continue;
            const auto name = CleanDesignName(item["name"].AsString());
            if (!name || FindDesign(out, *name) || !Decode(item["code"].AsString())) continue;
            out.push_back({ *name, item["code"].AsString() });
        }
        return out;
    }

    std::string WriteArmory(const std::vector<Design>& a_designs)
    {
        auto list = json::Value::Arr();
        for (const auto& d : a_designs) {
            auto item = json::Value::Obj();
            item.Set("name", json::Value::Str(d.name));
            item.Set("code", json::Value::Str(d.code));
            list.Push(std::move(item));
        }
        auto file = json::Value::Obj();
        file.Set("v", json::Value::Num(1));
        file.Set("designs", std::move(list));
        return file.Dump();
    }
}
