#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/heraldry/Arms.h"

// Share codes (docs/DESIGN.md §7): the arms as a short text to paste in a comment or a chat. "DH2-" and base64url of:
// format (2), shape, division, two tinctures (255: none), the ordinary count and each ordinary's type and tincture,
// the group count and each group's charge, tincture (254: counterchanged), count, arrangement and place, then a check
// byte. Every part is an index into the lists in Arms.h, which are append-only. DH1 was the page prototype's format.
// Format 3 (DHR-33) adds a line byte after the division and after each ordinary's tincture; format 4 (DHR-40) is format
// 3 with, after each group, a count of placed charges (0 or the group's count) and three bytes for each: dx and dy as
// signed bytes, size in percent. Format 5 (DHR-41) is format 4 with a mark of cadency byte at the end. Format 6
// (DHR-18) adds five bytes per group (armed, langued, crowned, held charge, held tincture); format 7 (DHR-21) adds a
// posture byte per group after those. Arms without lines, placements, a mark, beasts dressed or a posture other than
// rampant keep exactly the format 2 code they had.
namespace dovah::heraldry
{
    std::string         Encode(const Arms& a_arms);
    // nullopt for anything that isn't a whole, valid code (spaces round it and a missing prefix are forgiven); the
    // arms are checked like any other input and come back normalised
    std::optional<Arms> Decode(std::string_view a_code);

    // shared with the banners' DH3 codes (Banner.h)
    namespace codes
    {
        std::uint8_t                             Check(const std::vector<std::uint8_t>& a_bytes);
        std::string                              ToB64(const std::vector<std::uint8_t>& a_bytes);
        std::optional<std::vector<std::uint8_t>> FromB64(std::string_view a_text);
    }
}
