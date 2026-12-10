#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "core/heraldry/Arms.h"

// The blazon writer (docs/DESIGN.md §7): the arms in standard English blazon, in the usual order (field, main
// ordinary and the charges between it or the charges alone, the chief and what is on it, the bordure), tinctures
// after what they colour, "Or" capitalised. English only until the blazon's language is decided (§15).
namespace dovah::heraldry
{
    std::string Blazon(const Arms& a_arms);

    // DHR-19: a blazon read back into arms (on a_shape, which blazon doesn't name). When it can't be, no arms, and the
    // first word it couldn't place: where it starts and how long it is, in characters (at the end of the text, length
    // 0, when the blazon stops short).
    struct BlazonParse
    {
        std::optional<Arms> arms;
        std::size_t         at = 0, length = 0;
    };
    inline constexpr std::size_t kMaxBlazon = 600;
    BlazonParse ParseBlazon(std::string_view a_text, Shape a_shape);
}
