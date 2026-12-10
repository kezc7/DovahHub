#pragma once

#include <cstdint>
#include <string_view>

// DovahMenu's own version, inside DovahHub (DHUB-214): xmake.lua's menu_version, which the DovahHub target turns into
// the DOVAHMENU_VERSION_* defines, so the API's hostVersion and the list page report it. DovahMenu::Plugin, not
// Plugin: that is DovahHub's own (src/plugin.h).
#ifndef DOVAHMENU_VERSION_STRING
#    error "DOVAHMENU_VERSION_* are defined by the DovahHub target in xmake.lua (menu_version); build with xmake"
#endif

namespace DovahMenu::Plugin
{
    inline constexpr std::string_view NAME = "DovahMenu";
    inline constexpr std::uint32_t VERSION_MAJOR = DOVAHMENU_VERSION_MAJOR;
    inline constexpr std::uint32_t VERSION_MINOR = DOVAHMENU_VERSION_MINOR;
    inline constexpr std::uint32_t VERSION_PATCH = DOVAHMENU_VERSION_PATCH;
    inline constexpr std::string_view VERSION_STRING = DOVAHMENU_VERSION_STRING;
    // Packed like Magelight's: MAJOR*10000 + MINOR*100 + PATCH.
    inline constexpr std::uint32_t VERSION_NUMBER = VERSION_MAJOR * 10000 + VERSION_MINOR * 100 + VERSION_PATCH;
}
