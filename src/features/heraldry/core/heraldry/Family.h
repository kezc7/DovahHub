#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// DHR-49: the player's family as DovahHub's Family tab knows it (GetFamilyJson, DovahHub 0.98.3), the one place the
// spouse and children come from (DESIGN.md §10). Heraldry never reads marriage or adoption from the game itself.
namespace dovah::heraldry
{
    struct FamilyMember
    {
        std::string key;    // the actor's FormKey; "" for a child with no actor yet (a baby DovahHub knows of)
        std::string name;
        int         order = 0;  // children: 1 for the eldest; spouses: 0
        bool        dead = false;
        bool        operator==(const FamilyMember&) const = default;
    };

    struct Family
    {
        std::vector<FamilyMember> spouses, children;
        bool                      operator==(const Family&) const = default;

        // the spouse the player's arms are impaled with: the first living one
        const FamilyMember* Spouse() const;
        // a child by key, or nullptr
        const FamilyMember* Child(std::string_view a_key) const;
    };

    // GetFamilyJson's reply. Children keep DovahHub's order (eldest first where it knows, then as met), numbered from
    // 1 in it; a birthOrder DovahHub gives wins over the place in the list. nullopt for {"error":...} or anything that
    // isn't the shape documented in DovahHub_API.h.
    std::optional<Family> ParseFamily(std::string_view a_json);
}
