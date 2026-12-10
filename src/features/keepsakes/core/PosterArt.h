#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/Poster.h"

// What each hold's poster shows (DKS-7), kept in the co-save (record PSTA) so the face stays as it was when the tier
// was reached, whatever the player looks like now: a haircut afterwards is a disguise. The face is kept as its ink
// (kFace x kFace bytes, about 25 KB a hold), not as a file, so another save's cleanup can never lose it.
namespace keepsakes::poster
{
    struct Art
    {
        std::string               hold;
        Spec                      spec;         // tier, reward, description, epithet, seed, female; language is the
                                                // language it was last drawn in
        bool                      portrait = false;  // the face came from DovahHub's portrait (else the silhouette)
        double                    days = 0;     // when the tier was reached
        std::vector<std::uint8_t> ink;          // kFace * kFace, the face's ink

        texture::Image Face() const;            // the ink as the image Draw takes
        void           SetFace(const texture::Image& a_face);
    };

    class ArtTable
    {
    public:
        static constexpr std::uint32_t kVersion = 1;

        Art*                      Find(std::string_view a_hold);
        const Art*                Find(std::string_view a_hold) const;
        Art&                      Put(Art a_art);  // replaces the hold's
        bool                      Remove(std::string_view a_hold);
        const std::vector<Art>&   All() const { return _arts; }
        void                      Clear() { _arts.clear(); }

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<Art> _arts;
    };
}
