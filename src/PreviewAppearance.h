#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <string_view>
#include <vector>

namespace DovahHub
{
    // What a person looks like, from stable identities only (forms, the worn outfit, face data,
    // and the names and textures of the loaded meshes), never scene addresses: the same look after
    // a 3D reload or another load finds the copy already made, and a freed address can't match a
    // stale one. Copies are never freed, so a person gets at most kPreviewCopiesPerPerson.
    struct PreviewAppearance
    {
        std::uint32_t actor = 0;
        std::uint64_t outfit = 0;
        std::uint32_t race = 0;
        bool female = false;
        std::int32_t weight = 0;
        std::int32_t height = 0;
        std::uint32_t skinTone = 0;
        std::uint32_t hairColour = 0;
        std::vector<std::uint32_t> headParts;
        std::vector<std::int32_t> face;  // face sliders and parts, as whole numbers
        std::uint64_t models = 0;        // mesh names and diffuse textures, hashed in scene order

        auto operator<=>(const PreviewAppearance&) const = default;
    };

    inline constexpr int kPreviewCopiesPerPerson = 8;
    inline constexpr std::uint64_t kAppearanceHashSeed = 1469598103934665603ull;

    inline std::uint64_t HashAppearanceText(std::uint64_t a_hash, std::string_view a_text)
    {
        for (const char c : a_text) a_hash = (a_hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        return (a_hash ^ 0xFFu) * 1099511628211ull;  // ends each piece, so "ab"+"c" isn't "a"+"bc"
    }

    // Copies made for each person this session. Every new copy counts, including one that
    // replaces a copy that could not be reused.
    class PreviewCopyBudget
    {
    public:
        bool Full(std::uint32_t a_actor) const
        {
            const auto it = made.find(a_actor);
            return it != made.end() && it->second >= kPreviewCopiesPerPerson;
        }
        int Made(std::uint32_t a_actor) const
        {
            const auto it = made.find(a_actor);
            return it != made.end() ? it->second : 0;
        }
        void Add(std::uint32_t a_actor) { ++made[a_actor]; }
        // DHUB-228: a copy let go no longer counts against the person.
        void Released(std::uint32_t a_actor)
        {
            if (const auto it = made.find(a_actor); it != made.end() && it->second > 0) --it->second;
        }

    private:
        std::map<std::uint32_t, int> made;
    };
}
