#pragma once

#include <string_view>

#include "REL/Version.h"

namespace Plugin
{
    inline constexpr std::string_view NAME = "DovahHub";
    inline constexpr REL::Version VERSION{ 0, 95, 17, 0 };
#ifdef DOVAHHUB_VERSION_TEXT
    inline constexpr std::string_view VERSION_TEXT = DOVAHHUB_VERSION_TEXT;
#else
    inline constexpr std::string_view VERSION_TEXT = "";
#endif
}
