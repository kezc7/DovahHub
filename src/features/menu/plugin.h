#pragma once

#include <cstdint>
#include <string_view>

// The version lives in one place: set_version() in xmake.lua. The DovahMenu target turns it into the
// DOVAHMENU_VERSION_* defines, so the SKSE plugin info, the log line, the API's hostVersion and the
// hub page all report the same number. Bump it with scripts/deploy.ps1 (every deploy increments the
// patch number unless -NoBump is given).
#ifndef DOVAHMENU_VERSION_STRING
#    error "DOVAHMENU_VERSION_* are defined by the DovahMenu target in xmake.lua; build with xmake"
#endif

namespace Plugin
{
    inline constexpr std::string_view NAME = "DovahMenu";
    inline constexpr std::uint32_t VERSION_MAJOR = DOVAHMENU_VERSION_MAJOR;
    inline constexpr std::uint32_t VERSION_MINOR = DOVAHMENU_VERSION_MINOR;
    inline constexpr std::uint32_t VERSION_PATCH = DOVAHMENU_VERSION_PATCH;
    inline constexpr std::string_view VERSION_STRING = DOVAHMENU_VERSION_STRING;
    // Packed like Magelight's: MAJOR*10000 + MINOR*100 + PATCH.
    inline constexpr std::uint32_t VERSION_NUMBER = VERSION_MAJOR * 10000 + VERSION_MINOR * 100 + VERSION_PATCH;
}
