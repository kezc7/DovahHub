#include "core/heraldry/Family.h"

#include <algorithm>
#include <cmath>

#include "core/Json.h"

namespace dovah::heraldry
{
    const FamilyMember* Family::Spouse() const
    {
        const auto it = std::ranges::find_if(spouses, [](const FamilyMember& m) { return !m.dead && !m.key.empty(); });
        return it == spouses.end() ? nullptr : &*it;
    }

    const FamilyMember* Family::Child(std::string_view a_key) const
    {
        if (a_key.empty()) return nullptr;
        const auto it = std::ranges::find_if(children, [&](const FamilyMember& m) { return m.key == a_key; });
        return it == children.end() ? nullptr : &*it;
    }

    std::optional<Family> ParseFamily(std::string_view a_json)
    {
        const auto v = json::Parse(a_json);
        if (!v || !v->IsObject() || !(*v)["error"].IsNull()) return std::nullopt;
        const auto& spouses = (*v)["spouses"];
        const auto& children = (*v)["children"];
        if ((!spouses.IsNull() && !spouses.IsArray()) || (!children.IsNull() && !children.IsArray())) return std::nullopt;
        Family f;
        const auto member = [](const json::Value& a_m) -> std::optional<FamilyMember> {
            if (!a_m.IsObject() || !a_m["key"].IsString()) return std::nullopt;
            FamilyMember m;
            m.key = a_m["key"].AsString();
            m.name = a_m["name"].IsString() ? a_m["name"].AsString() : std::string();
            m.dead = a_m["dead"].AsBool();
            return m;
        };
        if (spouses.IsArray())
            for (const auto& s : spouses.Items())
                if (auto m = member(s); m && !m->key.empty()) f.spouses.push_back(std::move(*m));
        if (children.IsArray()) {
            // a birth order DovahHub gives is kept (the first to claim it); the others take the free places in turn
            std::vector<int> taken;
            for (const auto& c : children.Items()) {
                auto m = member(c);
                if (!m) continue;
                const auto said = c["birthOrder"].AsNumber(0);
                const int  order = said >= 1 && said <= 99 ? static_cast<int>(std::lround(said)) : 0;
                if (order && std::ranges::find(taken, order) == taken.end()) {
                    m->order = order;
                    taken.push_back(order);
                }
                f.children.push_back(std::move(*m));
            }
            int next = 1;
            for (auto& m : f.children) {
                if (m.order) continue;
                while (std::ranges::find(taken, next) != taken.end()) ++next;
                m.order = next;
                taken.push_back(next);
            }
            std::ranges::stable_sort(f.children, {}, &FamilyMember::order);
        }
        if (f.spouses.size() > 16) f.spouses.resize(16);
        if (f.children.size() > 32) f.children.resize(32);
        return f;
    }
}
